#pragma once

#include "UiActions.h"
#include "UiSession.h"
#include <asio/cancellation_signal.hpp>

// 流程持有工作階段及取消範圍；視覺父子關係不決定流程的生命週期。
class UiFlow
{
public:
    struct GameContext
    {
        MainScene& world;
        SubScene* location{ };
    };
    enum class GameExit
    {
        Completed,
        ReturnToTitle
    };

    explicit UiFlow(UiSession& session, UiPriority priority = UiPriority::Content) :
        session_(session), priority_(priority)
    {
    }

    [[nodiscard]] UiPresentation open(Widget& view)
    {
        return UiPresentation(*this, view, UiInputOwnership::Modal);
    }

    [[nodiscard]] UiPresentation openWithoutInput(Widget& view)
    {
        return UiPresentation(*this, view, UiInputOwnership::None);
    }

    template <class View> UiTask<typename View::Decision> run(View& view);

    template <class View> UiTask<typename View::Decision> choose(View& view)
    {
        return run(view);
    }

    UiTask<void> nextFrame()
    {
        return session_.loop_.nextFrame();
    }

    UiTask<void> delay(std::chrono::steady_clock::duration duration)
    {
        return session_.loop_.delay(duration);
    }

    UiFlow gameFlow(GameContext& game)
    {
        assert(priority_ == UiPriority::Content && !game_);
        return UiFlow(session_, game);
    }

    UiTask<GameExit> runGame(UiTask<int> workflow);
    void returnToTitle();

    void requestShutdown()
    {
        session_.requestShutdown();
    }

    bool ownsInput(const Widget& view) const
    {
        return session_.ownsInput(view);
    }

    bool inGame() const
    {
        return game_ != nullptr;
    }

    GameContext& game()
    {
        assert(game_);
        return *game_;
    }

    asio::any_io_executor executor()
    {
        return session_.loop_.executor();
    }

    class LocationScope
    {
    public:
        LocationScope(UiFlow& ui, SubScene& location) : game_(ui.game()), previous_(game_.location)
        {
            game_.location = &location;
        }

        ~LocationScope()
        {
            game_.location = previous_;
        }

    private:
        GameContext& game_;
        SubScene* previous_{ };
    };

private:
    friend class UiSession;
    friend class UiPresentation;
    friend class UiActionScope;

    UiFlow(UiSession& session, GameContext& game) :
        session_(session), game_(&game), navigation_(std::make_shared<UiSession::NavigationScope>())
    {
    }

    UiSession& session_;
    GameContext* game_{ };
    std::shared_ptr<UiSession::NavigationScope> navigation_;
    UiPriority priority_ = UiPriority::Content;
};

// 每次 run 的區域變數；返回前取消並等待所有工作。
class UiActionScope
{
public:
    UiActionScope(UiFlow flow, UiPresentationState& state, Widget& view);
    ~UiActionScope();
    UiTask<void> run();
    bool accept(Widget& source, const UiAction& action);
    void hover(UiHoverAction action);
    void update();

    bool busy() const
    {
        return action_.has_value();
    }

    void requestClose();
    bool acceptsResult() const;

private:
    enum class Kind
    {
        Foreground,
        Update
    };

    struct Action
    {
        UiAction invoke;
        Kind kind{ };
    };

    UiFlow flow_;
    UiPresentationState& state_;
    Widget& view_;
    std::optional<Action> action_;
    UiHoverAction hovered_;
    std::uint64_t hoverRevision_{ };
    UiOutput<bool> actionReady_;
    UiOutput<bool> hoverChanged_;
    UiOutput<bool> closed_;
    bool closing_{ };

    void ready();
    void enqueue(UiAction action, Kind kind);
    UiTask<void> runActions();
    UiTask<void> runHover();
    UiTask<void> waitForHoverChange(std::uint64_t revision);
    UiTask<void> waitForClose();
};

template <class View> UiTask<typename View::Decision> UiFlow::run(View& view)
{
    using Result = typename View::Decision;
    auto presentation = open(view);
    UiActionScope scope(*this, presentation.state_, view);
    auto& binding = view.decisions().binding();
    assert(!binding.accept);
    std::optional<Result> result;
    binding.accept = [&scope, &result](Result value)
    {
        if (result || !scope.acceptsResult())
        {
            return false;
        }
        result.emplace(std::move(value));
        scope.requestClose();
        return true;
    };
    UiScopeExit unbind(
        [&]
        {
            binding.accept = { };
        });
    co_await scope.run();
    assert(result);
    co_return std::move(*result);
}

namespace ui
{
template <class Callable> auto co_invoke(Callable callable)
{
    return [callable = std::move(callable)](UiFlow flow) mutable
    {
        return co_invoke<Callable, UiFlow>(callable, std::move(flow));
    };
}
}    //namespace ui
