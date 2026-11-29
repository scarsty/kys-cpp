#pragma once
#include "UiFlow.h"
#include "UiActions.h"
#include "UiLoop.h"
#include "UiSdlDriver.h"
class VirtualStick;

class UiSession
{
public:
    UiSession();
    ~UiSession();
    static UiSession& current();
    void start(UiTask<void> application);
    bool iterate();
    void enqueue(const SDL_Event& event) { driver_.enqueue(event); }
    void requestShutdown();
    void requestClose();
    void flushInput();
    UiTask<void> runGame(std::shared_ptr<MainScene> world);
    void returnToTitle();
    bool inGame() const { return leaveGame_.waiting(); }
    UiFlow content{*this, UiPriority::Content};
    UiFlow system{*this, UiPriority::System};
    const UiInputFocus& inputFocus() const { return driver_.inputFocus(); }
    void setRenderMessage(bool enabled) { driver_.setRenderMessage(enabled); }
    void useVirtualStick(bool enabled);
    void releaseVirtualButton(int button);

    template<class T> std::shared_ptr<T> findView() const
    {
        for (const auto& entry : layers_.entries() | std::views::reverse)
            if (auto view = std::dynamic_pointer_cast<T>(entry.presentation->view_)) return view;
        return {};
    }

private:
    friend class UiSdlDriver;
    friend class UiFlow;
    friend class UiPresentation;
    UiLayers<UiPresentation> layers_;
    RunNode* focusedView_{};
    UiPresentation* owner() const { return layers_.owner(); }
    void offer(EngineEvent input);
    void render();
    void windowResized();
    UiTask<void> supervise(UiTask<void> application);
    UiTask<void> systemDialogs();
    UiTask<void> tick();
    UiTask<void> display();
    UiSdlDriver driver_;
    UiLoop loop_;
    UiInput<bool> shutdown_, close_, leaveGame_;
    std::shared_ptr<VirtualStick> stick_;
    std::uint64_t generation_{};
    static UiSession* active_;
};
