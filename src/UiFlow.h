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

    void launch(UiTask<void> task);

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

    std::shared_ptr<UiActionScope> scope_;
    std::shared_ptr<void> invocation_;
    UiSession& session_;
    GameContext* game_{ };
    std::shared_ptr<UiSession::NavigationScope> navigation_;
    UiPriority priority_ = UiPriority::Content;
};

class UiActionScope : public std::enable_shared_from_this<UiActionScope>
{
public:
    UiActionScope(UiFlow flow, std::shared_ptr<UiPresentationState> state);
    void start(Widget& view);
    bool accept(std::shared_ptr<UiActionBinding> binding);
    void hover(std::shared_ptr<UiActionBinding> binding);
    void change(std::shared_ptr<UiActionBinding> binding);
    void update(Widget& view);
    bool busy() const
    {
        return foreground_;
    }
    void launch(UiTask<void> task, std::shared_ptr<void> invocation);
    void requestClose();
    bool acceptsResult() const;
    UiTask<void> wait();
    UiTask<void> stop();

private:
  enum class Kind
  {
      Foreground,
      Update,
      Hover,
      Change,
      Background
  };
    struct Work;
    UiFlow flow_;
    std::shared_ptr<UiPresentationState> state_;
    std::vector<std::shared_ptr<Work>> work_;
    std::weak_ptr<UiActionBinding> hovered_;
    std::weak_ptr<Work> hover_work_;
    std::shared_ptr<UiPendingValue<bool>> wake_;
    std::exception_ptr failure_;
    bool closing_{ };
    bool foreground_{ };
    void notify();
    void ready();
    void spawn(std::shared_ptr<Work> work, UiTask<void> task);
    UiTask<void> runUpdate(UiFlow flow, std::shared_ptr<UiActionBinding> binding);
    void enqueue(std::shared_ptr<UiActionBinding> binding, Kind kind);
    void finished(const std::shared_ptr<Work>& work, std::exception_ptr error);
};

template <class View>
UiTask<typename View::Decision> UiFlow::run(View& view)
{
    using Result = typename View::Decision;
    auto presentation = open(view);
    auto scope = std::make_shared<UiActionScope>(*this, presentation.state_);
    auto binding = view.decisions().binding();
    assert(!binding->accept);
    std::optional<Result> result;
    binding->accept = [scope, &result](Result value)
    {
        if (result || !scope->acceptsResult())
        {
            return false;
        }
        result.emplace(std::move(value));
        scope->requestClose();
        return true;
    };
    scope->start(view);
    std::exception_ptr failure;
    try
    {
        co_await scope->wait();
    } catch (...)
    {
        failure = std::current_exception();
    }
    binding->accept = { };
    // 清理必須能暫停；先完成子工作，再解除呈現及銷毀控制項。
    co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
    try
    {
        co_await scope->stop();
    } catch (...)
    {
        if (!failure)
        {
            failure = std::current_exception();
        }
    }
    view.action_scope_.reset();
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
