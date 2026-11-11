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

    template <class View>
    UiTask<typename View::Decision> run(View& view);

    template <class View>
    UiTask<typename View::Decision> choose(View& view)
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

    UiFlow(UiSession& session, GameContext& game) : session_(session), game_(&game), navigation_(std::make_shared<UiSession::NavigationScope>())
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
    void start();
    bool accept(Widget& source, const UiAction& action);
    void hover(UiHoverAction action);
    void update();
    bool busy() const
    {
        return foreground_;
    }
    void requestClose();
    bool acceptsResult() const;
    UiTask<void> wait();
    UiTask<void> stop();

  private:
    enum class Kind
    {
        Foreground,
        Update,
        Hover
    };
    struct Work;
    UiFlow flow_;
    UiPresentationState& state_;
    Widget& view_;
    std::vector<std::unique_ptr<Work>> work_;
    UiHoverAction hovered_;
    Work* hover_work_{};
    asio::steady_timer wake_;
    std::exception_ptr failure_;
    bool closing_{};
    bool foreground_{};
    void notify();
    UiTask<void> changed();
    void ready();
    UiTask<void> invoke(Work& work);
    void enqueue(UiAction action, Kind kind);
    void finished(Work& work, std::exception_ptr error);
};

template <class View>
UiTask<typename View::Decision> UiFlow::run(View& view)
{
    using Result = typename View::Decision;
    auto presentation = open(view);
    UiActionScope scope(*this, *presentation.state_, view);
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
    scope.start();
    std::exception_ptr failure;
    try
    {
        co_await scope.wait();
    }
    catch (...)
    {
        failure = std::current_exception();
    }
    binding.accept = {};
    // 清理必須能暫停；先完成子工作，再解除呈現及銷毀控制項。
    co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
    try
    {
        co_await scope.stop();
    }
    catch (...)
    {
        if (!failure)
        {
            failure = std::current_exception();
        }
    }
    co_await asio::this_coro::reset_cancellation_state(asio::enable_terminal_cancellation());
    if (failure)
    {
        std::rethrow_exception(failure);
    }
    assert(result);
    co_return std::move(*result);
}

namespace ui
{
template <class Callable>
auto co_invoke(Callable callable)
{
    return [callable = std::move(callable)](UiFlow flow) mutable
    {
        return co_invoke<Callable, UiFlow>(callable, std::move(flow));
    };
}
}    //namespace ui
