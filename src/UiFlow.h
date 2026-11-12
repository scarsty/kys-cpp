#pragma once

#include "UiActions.h"
#include "UiScreen.h"
#include "UiSession.h"
#include <boost/cobalt/channel.hpp>
#include <boost/cobalt/join.hpp>
#include <boost/cobalt/race.hpp>

// 流程持有工作階段及取消範圍；視覺父子關係不決定流程的生命週期。
class UiFlow
{
public:
    struct GameContext
    {
        MainScene& world;
        SubScene* location{ };
    };

    explicit UiFlow(UiSession& session, UiPriority priority = UiPriority::Content) :
        session_(session),
        priority_(priority)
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
    UiTask<typename View::Decision> run(View& view, UiTask<void> work = boost::cobalt::noop{ });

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

    UiTask<void> runGame(UiTask<int> workflow);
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

    boost::asio::any_io_executor executor()
    {
        return session_.loop_.executor();
    }

    class LocationScope
    {
    public:
        LocationScope(UiFlow& ui, SubScene& location) :
            game_(ui.game()),
            previous_(game_.location)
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
        session_(session),
        game_(&game),
        navigation_(std::make_shared<UiSession::NavigationScope>())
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
    UiTask<void> runActions();
    UiTask<void> runHover();
    bool accept(Widget& source, const UiAction& action);
    void hover(UiHoverAction action);

    bool busy() const
    {
        return !input_.waiting();
    }

private:
    UiFlow flow_;
    UiPresentationState& state_;
    Widget& view_;
    UiInput<UiAction> input_;
    UiHoverAction hovered_;
    UiInput<bool> hoverChanged_;
    UiTask<void> waitForHoverChange(std::uint64_t target);
};

template <class View>
UiTask<typename View::Decision> UiFlow::run(View& view, UiTask<void> work)
{
    using Result = typename View::Decision;
    boost::cobalt::channel<Result> result(0, executor());
    auto presentation = open(view);
    UiActionScope scope(*this, presentation.state_, view);
    auto& destination = static_cast<UiScreen<Result>&>(view).result_;
    assert(!destination);
    destination = &result;
    UiScopeExit unbind(
        [&]
        {
            destination = nullptr;
        });
    auto completed = co_await boost::cobalt::left_race(
        result.read(), boost::cobalt::join(scope.runActions(), scope.runHover(), std::move(work)));
    co_return boost::variant2::get<0>(std::move(completed));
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
