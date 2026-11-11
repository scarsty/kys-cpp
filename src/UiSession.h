#pragma once

#include "PointerInput.h"
#include "UiActivationGate.h"
#include "UiLoop.h"
#include "UiWait.h"
#include <asio/steady_timer.hpp>
#include <memory>
#include <vector>

class Widget;
class MainScene;
class SubScene;
class UiSession;
class UiFlow;
class UiActionScope;
template <class Command>
class BattleInbox;

enum class UiInputOwnership
{
    None,
    Modal
};

enum class UiPriority
{
    Content,
    System
};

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

    template <class T> [[nodiscard]] UiTask<T> waitFor(UiOutput<T>& output)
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
                    UiPresentation::decisionAccepted();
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
    friend class UiActionScope;
    template <class Command>
    friend class BattleInbox;
    UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input);
    static void decisionAccepted();
    UiSession& ui_;
    Widget* view_{ };
    UiInputOwnership inputOwnership_;
    UiPriority priority_;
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
    };

    UiSession();
    explicit UiSession(Driver driver,
        std::chrono::steady_clock::duration interval = std::chrono::milliseconds(16));
    ~UiSession();
    UiSession(const UiSession&) = delete;
    UiSession& operator=(const UiSession&) = delete;

    void run(UiTask<void> application);
    // 僅限應用程式入口；兩個流程共用執行器，任一結束後取消並等待另一個。
    void run(UiTask<void> application, UiTask<void> system);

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
    friend class UiActionScope;
    Driver driver_;
    UiLoop loop_;
    std::vector<UiPresentation*> presentations_;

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

    void attach(UiPresentation& presentation);
    void detach(UiPresentation& presentation);
    void renderFrame();
    std::optional<QueuedSdlEvent> pollInput(Widget* view, bool interactive, std::uint64_t cutoff);
    bool handleGlobalEvent(SDL_Event event);
    void dispatchInput();
    UiTask<void> serveSystemRequests();
    UiTask<int> showSystemExit(UiFlow& ui, bool inGame);
    void inputTransition();

    UiTask<void> supervise(UiTask<void> application, UiTask<void> system);
};
