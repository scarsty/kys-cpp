#pragma once

#include "PointerInput.h"
#include "UiActivationGate.h"
#include "UiInput.h"
#include "UiDiagnostics.h"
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

class UiPresentation
{
public:
    UiPresentation(const UiPresentation&) = delete;
    UiPresentation& operator=(const UiPresentation&) = delete;
    ~UiPresentation();

    [[nodiscard]] UiTask<void> presented();

private:
    friend class UiDiagnostics;
    friend class UiSession;
    friend class UiFlow;
    friend class UiActionScope;
    UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input);
    UiSession& ui_;
    Widget& view_;
    UiInputOwnership inputOwnership_;
    UiPriority priority_;
    bool presented_{ };
    std::uint64_t inputCutoff_{ };
};

// 主執行緒的呈現與輸入工作階段；視覺父子關係不參與流程管理。
class UiSession
{
public:
    // 平台邊界：正式工作階段使用 SDL；測試可提供記憶體中的輸入與呈現器。
    struct Driver
    {
        std::function<void()> present;
        std::function<void()> toggleFullscreen;
        std::function<void()> drawScrim;
        std::function<void()> modalDismissed;
        std::function<void(Widget*, bool, std::uint64_t)> dispatchInput;
        std::function<bool()> inputPending;
        std::function<std::uint64_t()> inputTime;
        std::function<void()> rejectHeldInput = []
        {
        };
        std::function<void(std::optional<SDL_Rect>)> textInput = [](auto)
        {
        };
        std::function<void()> drawDiagnostics = [] { };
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
    UiInputGate inputGate(const Widget* view) const;
    UiDiagnostics& diagnostics() { return diagnostics_; }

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
    friend class UiDiagnostics;
    friend class Widget;
    friend class UiPresentation;
    friend class UiFlow;
    friend class UiActionScope;
    Driver driver_;
    UiLoop loop_;
    UiDiagnostics diagnostics_{ *this };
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
    void endTextInput();

    void attach(UiPresentation& presentation);
    void detach(UiPresentation& presentation);
    void renderFrame();
    void pollInput(Widget* view, bool interactive, std::uint64_t cutoff);
    bool handleGlobalEvent(SDL_Event event);
    void dispatchInput();
    UiTask<void> serveInput();
    UiTask<void> serveSystemRequests();
    UiTask<int> showSystemExit(UiFlow& ui, bool inGame);
    void inputTransition();
    void cancelInputGestures(UiDecision reason = UiDecision::CaptureCancelled);
    UiPresentation* inputPresentation() const;
    Widget* interactiveView() const;

    UiTask<void> supervise(UiTask<void> application, UiTask<void> system);
};
