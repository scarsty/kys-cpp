#ifndef KYS_SRC_UI_SESSION_H
#define KYS_SRC_UI_SESSION_H

#include "UiInput.h"
#include "UiLoop.h"
#include "UiTypes.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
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
    friend class UiSession;
    friend class UiFlow;
    friend class UiActionScope;
    UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input);
    UiSession& ui_;
    Widget& view_;
    UiInputOwnership inputOwnership_;
    UiPriority priority_;
    UiSignal firstPresentation_;
    bool presented_{ };
};

// Main-thread presentation and input session; visual parent-child hierarchy does not participate in flow management.
class UiSession
{
public:
    // Platform boundary: production sessions use SDL, while tests supply in-memory input and rendering.
    struct Driver
    {
        std::function<void()> present;
        std::function<void()> drawScrim;
        std::function<void()> modalDismissed;
        std::function<void(UiSession&, Widget*, bool, std::uint64_t)> dispatchInput;
        std::function<bool()> inputPending;
        std::function<std::uint64_t()> inputTime;
        std::function<void()> rejectHeldInput = []
        {
        };
        std::function<void(std::optional<UiRect>)> textInput = [](auto)
        {
        };
    };

    explicit UiSession(Driver driver, std::chrono::steady_clock::duration animationInterval = UiLoop::AnimationInterval);
    ~UiSession();
    UiSession(const UiSession&) = delete;
    UiSession& operator=(const UiSession&) = delete;

    // Application entry point only; cancels and awaits remaining tasks once the flow finishes or shutdown is requested.
    void start(UiTask<void> application, UiTask<void> system);

    bool iterate() { return loop_.iterate(); }

    void stop();

    void requestShutdown();

    void requestClose();

    bool ownsInput(const Widget& view) const;
    Widget* inputOwner() const;

    struct NavigationScope
    {
        UiInput<bool> returnRequested;
    };

    struct CloseRequest
    {
        std::weak_ptr<NavigationScope> game;
    };

    [[nodiscard]] UiTask<CloseRequest> waitForCloseRequest();

private:
    friend class Widget;
    friend class UiPresentation;
    friend class UiFlow;
    friend class UiActionScope;
    friend class UiSdlDriver;
    Driver driver_;
    UiLoop loop_;
    std::vector<UiPresentation*> presentations_;
    std::vector<UiPresentation*> drawing_;

    std::weak_ptr<NavigationScope> gameNavigation_;

    UiInput<CloseRequest> closeRequests_;
    UiInput<bool> shutdownRequested_;
    Widget* textInputTarget_{ };
    std::optional<UiRect> textInputArea_;
    std::optional<std::uint64_t> inputCutoff_;
    bool windowInteractive_ = true;
    void updateTextInput();
    void endTextInput();

    void attach(UiPresentation& presentation);
    void detach(UiPresentation& presentation);
    void renderFrame();
    void dispatchInput();
    UiTask<void> serveInput();
    void inputTransition();
    void cancelInputGestures();
    UiPresentation* inputPresentation() const;
    Widget* interactiveView() const;

    UiTask<void> supervise(UiTask<void> application, UiTask<void> system);
};

#endif // KYS_SRC_UI_SESSION_H
