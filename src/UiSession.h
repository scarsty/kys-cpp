#pragma once

#include "UiLoop.h"
#include "PointerInput.h"
#include "UiWait.h"
#include "UiActivationGate.h"
#include <asio/steady_timer.hpp>
#include <memory>
#include <vector>

class Widget;
class MainScene;
class SubScene;
class UiSession;
class UiFlow;
template <class Command>
class BattleInbox;

struct UiPresentationState
{
    bool live = true;
    bool armed{ };
    bool waiting{ };
    bool rearm{ };
    bool presented{ };
    unsigned blocks{ };
    std::uint64_t generation{ };
    std::uint64_t ingressCutoff{ };
    std::function<void()> cancelWait;
    std::function<void()> accepted;
    bool active{ };
    bool tickOnly{ };
    bool acquiring{ };
    std::pair<std::uint64_t, std::uint64_t> layoutRevision{ };
    std::function<void()> frameWait;
};

class UiInputBlock
{
public:
    explicit UiInputBlock(std::shared_ptr<UiPresentationState> state) : state_(std::move(state))
    {
        ++state_->blocks;
        state_->armed = false;
    }
    UiInputBlock(UiInputBlock&&) noexcept = default;
    UiInputBlock(const UiInputBlock&) = delete;
    ~UiInputBlock()
    {
        if (!state_)
        {
            return;
        }
        assert(state_->blocks > 0);
        if (--state_->blocks == 0)
        {
            state_->rearm = state_->waiting;
            state_->presented = false;
            state_->tickOnly = false;
            state_->acquiring = false;
        }
    }

private:
    std::shared_ptr<UiPresentationState> state_;
};

class UiPresentation
{
public:
    UiPresentation(UiPresentation&& other) noexcept;
    UiPresentation(const UiPresentation&) = delete;
    UiPresentation& operator=(const UiPresentation&) = delete;
    ~UiPresentation();

    template <class T>
    [[nodiscard]] UiTask<T> next(UiOutput<T>& output)
    {
        auto state = state_;
        co_return co_await uiAwaitValue<T>([state, binding = output.binding()](auto pending)
                                           {
                                               assert(state->live && !state->waiting && !binding->accept);
                                               state->waiting = true;
                                               state->rearm = true;
                                               state->presented = false;
                                               state->armed = false;
                                               state->acquiring = false;
                                               state->cancelWait = [pending]
                                               {
                                                   pending->finish(asio::error::operation_aborted);
                                               };
                                               pending->disconnect = [state, binding]
                                               {
                                                   binding->accept = { };
                                                   state->waiting = false;
                                                   state->armed = false;
                                                   state->cancelWait = { };
                                               };
                                               binding->accept = [state, pending](T value)
                                               {
                                                   if (!state->live || !state->active || !state->armed || state->blocks)
                                                   {
                                                       return false;
                                                   }
                                                   state->accepted();
                                                   pending->finish({ }, std::move(value));
                                                   return true;
                                               };
                                           });
    }

    [[nodiscard]] UiInputBlock blockInput()
    {
        return UiInputBlock(state_);
    }
    [[nodiscard]] UiTask<void> presented();

private:
    friend class UiSession;
    friend class UiFlow;
    template <class Command>
    friend class BattleInbox;
    UiPresentation(UiSession& ui, Widget& view, bool draw, bool input,
                   std::shared_ptr<Widget> owner = { }, bool system = false);
    UiSession& ui_;
    Widget* view_{ };
    std::shared_ptr<Widget> owner_;
    bool draw_{ };
    bool input_{ };
    bool system_{ };
    bool attached_ = true;
    std::shared_ptr<UiPresentationState> state_ = std::make_shared<UiPresentationState>();
};

// 主執行緒的呈現與輸入工作階段；視覺父子關係不參與流程管理。
class UiSession
{
public:
    // 平台邊界：正式工作階段使用 SDL；測試可提供記憶體中的輸入與呈現器。
    struct Driver
    {
        std::function<void()> present;
        std::function<void()> pumpEvents;
        std::function<void()> resetPrimaryPointer;
        std::function<void()> toggleFullscreen;
        std::function<void()> drawScrim;
        std::function<void()> modalDismissed;
        std::function<std::optional<QueuedSdlEvent>(Widget*, bool, std::uint64_t)> dispatchInput;
        std::function<bool()> inputPending;
        std::function<std::uint64_t()> inputTime;
        std::function<void()> acquireInput = []
        {
        };
        std::function<bool()> activationsReleased = []
        {
            return true;
        };
        std::function<void(std::optional<SDL_Rect>)> textInput = [](auto)
        {
        };
        std::function<UiTask<int>(UiFlow&, bool)> systemPrompt;
    };

    UiSession();
    explicit UiSession(Driver driver,
                       std::chrono::steady_clock::duration interval = std::chrono::milliseconds(16));
    ~UiSession();
    UiSession(const UiSession&) = delete;
    UiSession& operator=(const UiSession&) = delete;

    template <class T>
    T run(UiTask<T> task)
    {
        return loop_.run(supervise(std::move(task)));
    }

    [[nodiscard]] UiPresentation show(std::shared_ptr<Widget> view);
    [[nodiscard]] UiPresentation layer(std::shared_ptr<Widget> view);
    [[nodiscard]] UiPresentation capture(std::shared_ptr<Widget> view);
    [[nodiscard]] UiPresentation show(Widget& view);
    [[nodiscard]] UiPresentation layer(Widget& view);
    [[nodiscard]] UiPresentation capture(Widget& view);

    [[nodiscard]] UiTask<void> frames(int count = 1, std::function<void()> overlay = { });
    [[nodiscard]] UiTask<void> delay(std::chrono::steady_clock::duration duration);
    void requestShutdown();
    void requestClose()
    {
        systemRequests_.publish({ gameNavigation_ });
    }
    bool ownsInput(const Widget& view) const;
    Widget* inputOwner() const;
    void resetPrimaryPointer()
    {
        driver_.resetPrimaryPointer();
    }
    void toggleFullscreen()
    {
        driver_.toggleFullscreen();
    }
    void drawScrim()
    {
        driver_.drawScrim();
    }

    struct NavigationScope
    {
        asio::cancellation_signal cancellation;
        bool returnToTitle{ };
    };

private:
    friend class UiPresentation;
    friend class UiFlow;
    Driver driver_;
    UiLoop loop_;
    std::vector<UiPresentation*> presentations_;
    struct Overlay
    {
        Widget* owner{ };
        std::function<void()> draw;
    };
    std::vector<Overlay> overlays_;
    std::weak_ptr<NavigationScope> gameNavigation_;
    struct SystemRequest
    {
        std::weak_ptr<NavigationScope> game;
    };
    UiOutput<SystemRequest> systemRequests_;
    bool shutdown_{ };
    UiActivationGate activationGate_;
    Widget* textInputTarget_{ };
    std::optional<SDL_Rect> textInputArea_;
    bool windowInteractive_ = true;
    void updateTextInput();
    struct ServiceCompletion
    {
        bool done{ };
        bool stopping{ };
        std::exception_ptr error;
        UiOutput<bool> closed;
    };

    void attach(UiPresentation& presentation);
    void detach(UiPresentation& presentation);
    void renderFrame();
    std::optional<QueuedSdlEvent> pollInput(Widget* view, bool interactive, std::uint64_t cutoff);
    bool handleGlobalEvent(SDL_Event event);
    void dispatchInput();
    UiTask<void> serveSystemRequests();
    UiTask<int> showSystemExit(UiFlow& ui, bool inGame);
    void inputTransition();

    template <class T>
    UiTask<T> supervise(UiTask<T> task)
    {
        const auto executor = co_await asio::this_coro::executor;
        asio::cancellation_signal serviceCancellation;
        auto service = std::make_shared<ServiceCompletion>();
        asio::co_spawn(executor, serveSystemRequests(),
                       asio::bind_cancellation_slot(serviceCancellation.slot(),
                                                    [this, service](std::exception_ptr error)
                                                    {
                                                        if (!service->stopping)
                                                        {
                                                            service->error = error;
                                                        }
                                                        service->done = true;
                                                        service->closed.publish(true);
                                                        if (!service->stopping)
                                                        {
                                                            if (!service->error)
                                                            {
                                                                service->error = std::make_exception_ptr(std::logic_error("System service exited"));
                                                            }
                                                            requestShutdown();
                                                        }
                                                    }));
        std::exception_ptr error;
        std::optional<std::conditional_t<std::is_void_v<T>, bool, T>> result;
        try
        {
            if constexpr (std::is_void_v<T>)
            {
                co_await std::move(task);
                result = true;
            }
            else
            {
                result = co_await std::move(task);
            }
        } catch (...)
        {
            error = std::current_exception();
        }
        service->stopping = true;
        serviceCancellation.emit(asio::cancellation_type::all);
        co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
        if (!service->done)
        {
            co_await uiAwaitOutput(service->closed);
        }
        if (service->error)
        {
            std::rethrow_exception(service->error);
        }
        if (error)
        {
            try
            {
                std::rethrow_exception(error);
            } catch (const asio::system_error& failure)
            {
                if (!shutdown_ || failure.code() != asio::error::operation_aborted)
                {
                    throw;
                }
            }
        }
        if constexpr (!std::is_void_v<T>)
        {
            co_return result ? std::move(*result) : T{ };
        }
    }
};
