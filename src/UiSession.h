#pragma once

#include "PointerInput.h"
#include "UiActivationGate.h"
#include "UiInput.h"
#include "UiLoop.h"
#include <memory>
#include <vector>

class Widget;
class MainScene;
class SubScene;
class UiSession;
class UiFlow;
class UiActionScope;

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

// 輸入只沿單一路徑啟用：停用 → 取得輸入 → 等待放開 → 就緒。
struct UiPresentationState
{
    enum class Input
    {
        Disabled,
        Acquire,
        Release,
        Ready
    };

    bool active{ };
    bool presented{ };
    unsigned blocks{ };
    Input input{ };
    std::uint64_t ingressCutoff{ };

    bool acceptsInput() const
    {
        return active && presented && !blocks && input == Input::Ready;
    }

    void requestInput()
    {
        input = Input::Acquire;
        presented = false;
    }

    void suspendInput()
    {
        input = Input::Disabled;
    }

    void invalidateInput()
    {
        if (input != Input::Disabled)
        {
            requestInput();
        }
        presented = false;
    }
};

class UiInputBlock
{
public:
    explicit UiInputBlock(UiPresentationState& state) :
        state_(state)
    {
        ++state_.blocks;
        state_.invalidateInput();
    }

    UiInputBlock(const UiInputBlock&) = delete;
    UiInputBlock& operator=(const UiInputBlock&) = delete;

    ~UiInputBlock()
    {
        assert(state_.blocks > 0);
        if (--state_.blocks == 0)
        {
            state_.invalidateInput();
        }
    }

private:
    UiPresentationState& state_;
};

class UiPresentation
{
public:
    UiPresentation(const UiPresentation&) = delete;
    UiPresentation& operator=(const UiPresentation&) = delete;
    ~UiPresentation();

    [[nodiscard]] UiInputBlock blockInput()
    {
        return UiInputBlock(state_);
    }

    [[nodiscard]] UiTask<void> presented();

private:
    friend class UiSession;
    friend class UiFlow;
    friend class UiActionScope;
    UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input);
    UiSession& ui_;
    Widget& view_;
    UiInputOwnership inputOwnership_;
    UiPriority priority_;
    UiPresentationState state_;
};

// 主執行緒的呈現與輸入工作階段；視覺父子關係不參與流程管理。
class UiSession
{
public:
    // 平台邊界：正式工作階段使用 SDL；測試可提供記憶體中的輸入與呈現器。
    struct Driver
    {
        std::function<void()> present;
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
    explicit UiSession(Driver driver, std::chrono::steady_clock::duration interval = std::chrono::milliseconds(16));
    ~UiSession();
    UiSession(const UiSession&) = delete;
    UiSession& operator=(const UiSession&) = delete;

    void start(UiTask<void> application);
    // 僅限應用程式入口；流程結束或收到關閉通知後，取消並等待其餘工作。
    void start(UiTask<void> application, UiTask<void> system);

    bool iterate() { return loop_.iterate(); }

    void stop();
    void enqueueEvent(const SDL_Event& event);

    void requestShutdown();

    void requestClose()
    {
        systemRequests_.offer({ gameNavigation_ });
    }

    bool ownsInput(const Widget& view) const;
    Widget* inputOwner() const;

    void resetPrimaryPointer()
    {
        driver_.resetPrimaryPointer();
    }

    void toggleFullscreen();

    void drawScrim()
    {
        driver_.drawScrim();
    }

    struct NavigationScope
    {
        UiInput<bool> returnRequested;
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

    UiInput<SystemRequest> systemRequests_;
    UiInput<bool> shutdownRequested_;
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
    UiTask<void> serveInput();
    UiTask<void> serveSystemRequests();
    UiTask<int> showSystemExit(UiFlow& ui, bool inGame);
    void inputTransition();

    UiTask<void> supervise(UiTask<void> application, UiTask<void> system);
};
