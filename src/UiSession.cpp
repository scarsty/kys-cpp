#include "UiSession.h"
#include "McpServer.h"
#include "RunNode.h"
#include "VirtualStick.h"
#include "UISystem.h"
#include "MainScene.h"
#include <boost/cobalt/race.hpp>
#include <cassert>

UiSession* UiSession::active_{};

UiSession::UiSession()
{
    assert(!active_);
    active_ = this;
}

UiSession::~UiSession()
{
    boost::asio::post(loop_.executor(), [this] { requestShutdown(); });
    loop_.finish();
    assert(layers_.entries().empty());
    active_ = nullptr;
}

UiSession& UiSession::current()
{
    assert(active_);
    return *active_;
}

void UiSession::start(UiTask<void> application)
{
    loop_.start(supervise(std::move(application)));
}

UiTask<void> UiSession::supervise(UiTask<void> application)
{
    co_await boost::cobalt::left_race(shutdown_.wait(), systemDialogs(), std::move(application), tick(), display());
}

UiTask<void> UiSession::systemDialogs()
{
    for (;;)
    {
        co_await close_.wait();
        co_await UISystem::askExit(system, true);
    }
}

bool UiSession::iterate()
{
    if (!loop_.poll()) return false;
    while (driver_.dispatchOne(*this))
        if (!loop_.poll()) return false;

    auto& mcp = McpServer::instance();
    if (auto* top = owner(); top && mcp.enabled())
    {
        const bool interactive = driver_.focused() && top->interactive();
        mcp.pump(top->view_.get(), interactive);
        EngineEvent input;
        if (interactive && mcp.takeEvent(input))
        {
            offer(std::move(input));
        }
    }
    return loop_.iterate();
}

void UiSession::requestShutdown() { shutdown_.offer(true); }
void UiSession::requestClose() { close_.offer(true); }
void UiSession::returnToTitle() { leaveGame_.offer(true); }

UiTask<void> UiSession::runGame(std::shared_ptr<MainScene> world)
{
    UiFlow::GameContext game{*world};
    UiFlow flow(*this, game);
    co_await boost::cobalt::left_race(leaveGame_.wait(), flow.runScene(std::move(world)));
}

void UiSession::flushInput()
{
    ++generation_;
    McpServer::instance().discardPendingInput();
    if (focusedView_ && driver_.inputFocus().hasTouchPointer()) focusedView_->cancelPointer();
    driver_.inputTransition();
    if (stick_) stick_->cancelGestures();
    auto* top = owner();
    auto* focused = top && driver_.focused() ? top->view_.get() : nullptr;
    if (focused != focusedView_)
    {
        if (focusedView_) focusedView_->onInputFocus(false);
        focusedView_ = focused;
        if (focusedView_) focusedView_->onInputFocus(true);
    }
}

void UiSession::offer(EngineEvent e)
{
    if (e.type == EVENT_POINTER_CANCEL)
    {
        if (focusedView_) focusedView_->cancelPointer();
        return;
    }
    auto* top = owner();
    if (!driver_.focused() || !top || !top->actions_ || top->view_->exit_) return;
    const bool pointer = e.type == EVENT_MOUSE_MOTION || e.type == EVENT_MOUSE_BUTTON_DOWN || e.type == EVENT_MOUSE_BUTTON_UP;
    Engine::ScopedMousePosition mouse(pointer, int(e.x), int(e.y));
    UiActions actions;
    if (!top->interactive())
    {
        top->view_->onBusyInput(e);
        return;
    }
    top->view_->routeInput(e, actions, *top->view_->flow_);
    top->actions_->dispatch(std::move(actions), generation_);
}

void UiSession::useVirtualStick(bool enabled)
{
    if (enabled && !stick_) stick_ = std::make_shared<VirtualStick>();
    if (!enabled && stick_)
    {
        stick_->cancelGestures();
        stick_.reset();
    }
}

void UiSession::releaseVirtualButton(int button)
{
    boost::asio::post(loop_.executor(), [this, button, generation = generation_] {
        if (generation == generation_) offer(EngineEvent{.type = EVENT_GAMEPAD_BUTTON_UP, .button = button});
    });
}

void UiSession::windowResized()
{
    for (auto& entry : layers_.entries())
        if (entry.layer != UiLayer::InputOnly) entry.presentation->view_->onWindowResized();
    if (stick_) stick_->onWindowResized();
}

UiTask<void> UiSession::tick()
{
    for (;;)
    {
        co_await loop_.nextAnimationTick();
        for (auto& entry : layers_.entries())
            if (entry.layer != UiLayer::InputOnly) entry.presentation->view_->backRunSelfChilds(loop_.animationFrame());
        auto* top = owner();
        if (!top || !driver_.focused()) continue;
        if (stick_) stick_->sample();
        top->view_->checkFrame();
        if (!top->interactive() || top->view_->exit_) continue;
        UiActions work;
        top->view_->tickControls(work);
        top->actions_->dispatch(std::move(work), generation_);
        if (top->interactive()) top->sceneTick_.offer(true);
    }
}

UiTask<void> UiSession::display()
{
    for (;;)
    {
        co_await loop_.nextDisplayFrame();
        render();
    }
}

void UiSession::render()
{
    const auto& entries = layers_.entries();
    auto begin = entries.begin();
    for (auto it = begin; it != entries.end(); ++it)
        if (it->priority == UiPriority::Content && it->layer != UiLayer::InputOnly && it->presentation->view_->full_window_) begin = it;
    for (auto it = begin; it != entries.end(); ++it)
        if (it->priority == UiPriority::Content && it->layer != UiLayer::InputOnly) it->presentation->view_->drawSelfChilds();
    if (stick_) stick_->drawSelfChilds();
    for (auto& entry : entries)
        if (entry.priority == UiPriority::System && entry.layer != UiLayer::InputOnly) entry.presentation->view_->drawSelfChilds();
    driver_.present();
}
