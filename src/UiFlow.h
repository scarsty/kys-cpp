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

    explicit UiFlow(UiSession& session, UiPriority priority = UiPriority::Content) :
        session_(session), priority_(priority)
    {
    }

    [[nodiscard]] UiPresentation show(Widget& view)
    {
        return UiPresentation(*this, view, UiInputOwnership::Modal);
    }

    [[nodiscard]] UiPresentation showWithoutInput(Widget& view)
    {
        return UiPresentation(*this, view, UiInputOwnership::None);
    }

    template <class View>
    UiTask<typename View::Decision> choose(View& view)
    {
        auto screen = show(view);
        co_return co_await screen.waitFor(view.decisions());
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

    UiFlow(UiSession& session, GameContext& game) : session_(session), game_(&game), navigation_(std::make_shared<UiSession::NavigationScope>())
    {
    }

    UiSession& session_;
    GameContext* game_{ };
    std::shared_ptr<UiSession::NavigationScope> navigation_;
    UiPriority priority_ = UiPriority::Content;
};
