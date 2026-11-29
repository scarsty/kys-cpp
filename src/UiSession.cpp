#include "UiSession.h"
#include "McpServer.h"
#include "RunNode.h"
#include "VirtualStick.h"
#include "UISystem.h"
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
    assert(presentations_.empty());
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
        const bool interactive = top->actions_ && top->actions_->ready();
        mcp.pump(top->view_.get(), interactive);
        UiEvent input;
        if (interactive && mcp.takeEvent(input.event))
        {
            input.synthetic = true;
            offer(std::move(input));
        }
    }
    return loop_.iterate();
}

void UiSession::requestShutdown() { shutdown_.offer(true); }
void UiSession::requestClose() { close_.offer(true); }
void UiSession::returnToTitle() { leaveGame_.offer(true); }

UiTask<void> UiSession::runGame(UiTask<int> game)
{
    co_await boost::cobalt::left_race(leaveGame_.wait(), std::move(game));
}

UiPresentation* UiSession::owner() const
{
    for (auto priority : {UiPriority::System, UiPriority::Content})
        for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
            if ((*it)->priority_ == priority && (*it)->layer_ != UiLayer::Decoration) return *it;
    return nullptr;
}

void UiSession::flushInput()
{
    ++generation_;
    McpServer::instance().discardPendingInput();
    driver_.inputTransition();
    auto* top = owner();
    auto* focused = top && driver_.focused() ? top->view_.get() : nullptr;
    if (focused != focusedView_)
    {
        if (focusedView_) focusedView_->onInputFocus(false);
        focusedView_ = focused;
        if (focusedView_) focusedView_->onInputFocus(true);
    }
}

void UiSession::offer(UiEvent input)
{
    auto* top = owner();
    if (!top || !top->actions_ || top->view_->exit_) return;
    auto& e = input.unpack();
    const bool motion = e.type == EVENT_MOUSE_MOTION;
    const bool pointer = motion || e.type == EVENT_MOUSE_BUTTON_DOWN || e.type == EVENT_MOUSE_BUTTON_UP;
    Engine::ScopedMousePosition mouse(input.synthetic && pointer,
        pointer ? int(motion ? e.motion.x : e.button.x) : 0,
        pointer ? int(motion ? e.motion.y : e.button.y) : 0);
    UiActions actions;
    if (stick_) stick_->filterPointer(e);
    if (!top->actions_->ready())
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
    if (!enabled) stick_.reset();
}

void UiSession::windowResized()
{
    for (auto* p : presentations_)
        if (p->layer_ != UiLayer::InputOnly) p->view_->onWindowResized();
    if (stick_) stick_->onWindowResized();
}

UiTask<void> UiSession::tick()
{
    for (;;)
    {
        co_await loop_.nextAnimationTick();
        for (auto* p : presentations_)
            if (p->layer_ != UiLayer::InputOnly) p->view_->backRunSelfChilds(loop_.animationFrame());
        auto* top = owner();
        if (!top || !driver_.focused()) continue;
        if (stick_) stick_->sample();
        top->view_->checkFrame();
        if (!top->actions_ || !top->actions_->ready() || top->view_->exit_) continue;
        UiActions work;
        top->view_->tickControls(work);
        top->actions_->dispatch(std::move(work), generation_);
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
    auto begin = presentations_.begin();
    for (auto it = begin; it != presentations_.end(); ++it)
        if ((*it)->priority_ == UiPriority::Content && (*it)->layer_ != UiLayer::InputOnly && (*it)->view_->full_window_) begin = it;
    for (auto it = begin; it != presentations_.end(); ++it)
        if ((*it)->priority_ == UiPriority::Content && (*it)->layer_ != UiLayer::InputOnly) (*it)->view_->drawSelfChilds();
    if (stick_) stick_->drawSelfChilds();
    for (auto* p : presentations_)
        if (p->priority_ == UiPriority::System && p->layer_ != UiLayer::InputOnly) p->view_->drawSelfChilds();
    RunNode::present();
}
