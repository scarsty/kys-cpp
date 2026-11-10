#pragma once

#include "UiSession.h"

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

    explicit UiFlow(UiSession& session) : session_(session)
    {
    }

    UiPresentation show(Widget& view)
    {
        return present(view, true, true);
    }

    UiPresentation layer(Widget& view)
    {
        return present(view, true, false);
    }

    UiPresentation capture(Widget& view)
    {
        return present(view, false, true);
    }

    UiPresentation show(std::shared_ptr<Widget> view)
    {
        return present(*view, true, true, view);
    }

    UiPresentation layer(std::shared_ptr<Widget> view)
    {
        return present(*view, true, false, view);
    }

    UiPresentation capture(std::shared_ptr<Widget> view)
    {
        return present(*view, false, true, view);
    }

    template <class View>
    UiTask<typename View::Decision> choose(View& view)
    {
        auto screen = show(view);
        co_return co_await screen.next(view.decisions());
    }

    template <class View>
    UiTask<typename View::Decision> choose(std::shared_ptr<View> view)
    {
        co_return co_await choose(*view);
    }

    template <class View>
    UiTask<int> wait(View& view)
    {
        auto screen = capture(view);
        co_return co_await screen.next(view.decisions());
    }

    template <class View>
    UiTask<int> wait(std::shared_ptr<View> view)
    {
        co_return co_await wait(*view);
    }

    template <class View>
    UiTask<int> chooseAt(std::shared_ptr<View> view, int x, int y)
    {
        view->setPosition(x, y);
        co_return co_await choose(view);
    }

    template <class View, class Role>
    UiTask<int> chooseAs(std::shared_ptr<View> view, Role role)
    {
        view->setRole(role);
        co_return co_await choose(view);
    }

    UiTask<void> nextFrame()
    {
        return session_.frames();
    }

    UiTask<void> frames(int count = 1, std::function<void()> overlay = { })
    {
        return session_.frames(count, std::move(overlay));
    }

    UiTask<void> delay(std::chrono::steady_clock::duration duration)
    {
        return session_.delay(duration);
    }

    UiFlow gameFlow(GameContext& game)
    {
        assert(!system_ && !game_);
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

    UiFlow(UiSession& session, GameContext& game) : session_(session), game_(&game), navigation_(std::make_shared<UiSession::NavigationScope>())
    {
    }

    UiSession& session_;
    GameContext* game_{ };
    std::shared_ptr<UiSession::NavigationScope> navigation_;
    bool system_{ };
    UiPresentation present(Widget& view, bool draw, bool input, std::shared_ptr<Widget> owner = { });
};
