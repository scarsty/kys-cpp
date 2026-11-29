#include "UiSession.h"
#include "McpServer.h"
#include "RunNode.h"
#include "UISystem.h"
#include <boost/cobalt/race.hpp>
#include <cassert>

UiSession* UiSession::active_{};

UiSession::UiSession() : loop_([this] { render(); })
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
    co_await boost::cobalt::left_race(shutdown_.wait(), systemDialogs(), std::move(application), serveInput());
}

UiTask<void> UiSession::systemDialogs()
{
    for (;;)
    {
        co_await close_.wait();
        co_await UISystem::askExit(1);
    }
}

UiTask<void> UiSession::serveInput()
{
    auto& mcp = McpServer::instance();
    for (;;)
    {
        driver_.dispatch(*this);
        if (auto* top = owner(); top && mcp.enabled())
        {
            mcp.pump(&top->view, top->interactive);
            UiEvent input;
            if (top->interactive && mcp.takeEvent(input.event))
            {
                input.synthetic = true;
                offer(std::move(input));
            }
        }
        co_await loop_.nextDisplayFrame();
    }
}

void UiSession::requestShutdown() { shutdown_.offer(true); }
void UiSession::requestClose() { close_.offer(true); }
void UiSession::returnToTitle() { leaveGame_.offer(true); }

UiTask<void> UiSession::runGame(UiTask<int> game)
{
    co_await boost::cobalt::left_race(leaveGame_.wait(), std::move(game));
}

UiSession::Presentation* UiSession::owner() const
{
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
        if ((*it)->priority == UiPriority::System) return *it;
    return presentations_.empty() ? nullptr : presentations_.back();
}

void UiSession::flushInput()
{
    ++generation_;
    for (auto* presentation : presentations_) presentation->events.clear();
    McpServer::instance().discardPendingInput();
    driver_.inputTransition();
    auto* top = owner();
    auto* focused = top && driver_.focused() ? &top->view : nullptr;
    if (focused != focusedView_)
    {
        if (focusedView_) focusedView_->onInputFocus(false);
        focusedView_ = focused;
        if (focusedView_) focusedView_->onInputFocus(true);
    }
}

void UiSession::offer(UiEvent input)
{
    if (auto* top = owner(); top && top->interactive)
    {
        auto& events = top->events;
        if (!events.empty() && input.event.type == SDL_EVENT_MOUSE_MOTION &&
            events.back().event.type == SDL_EVENT_MOUSE_MOTION)
            events.back() = std::move(input);
        else
            events.push_back(std::move(input));
    }
}

UiTask<int> UiSession::runView(std::shared_ptr<RunNode> view, bool draw, UiPriority priority)
{
    const bool system = priority == UiPriority::System;
    if (!system && !RunNode::root_.empty() && RunNode::root_.back()->exit_) co_return 1;
    Presentation presentation{*view, priority};
    auto* previous = owner();
    presentations_.push_back(&presentation);
    if (previous != owner()) flushInput();
    if (draw && !system) RunNode::addIntoDrawTop(view);
    view->exit_ = false;
    view->visible_ = true;
    UiScopeExit cleanup([&]
    {
        view->running_ = false;
        view->onExit();
        if (draw && !system) RunNode::removeFromDraw(view);
        const bool owned = owner() == &presentation;
        std::erase(presentations_, &presentation);
        if (owned) flushInput();
    });
    // A nested modal must read its own pointer position, including during entrance.
    Engine::ScopedMousePosition mouse(false, 0, 0);
    co_await view->onEntrance();
    view->running_ = true;
    while (!view->exit_)
    {
        presentation.interactive = true;
        // Original scene controllers advance combat and movement once per tick.
        // Input bursts must not advance their simulation multiple times in one frame.
        co_await presentation.wake.wait();
        presentation.interactive = false;
        if (view->exit_) break;
        if (owner() != &presentation) continue;
        UiEvent input;
        if (!presentation.events.empty())
        {
            input = std::move(presentation.events.front());
            presentation.events.pop_front();
        }
        co_await view->dispatch(input.unpack(), true, input.synthetic);
        view->checkFrame();
    }
    co_return view->result_;
}

void UiSession::windowResized()
{
    RunNode::notifyWindowResized();
    for (auto* presentation : presentations_)
        if (presentation->priority == UiPriority::System) presentation->view.onWindowResized();
}

void UiSession::render()
{
    RunNode::drawAll();
    if (overlay_) overlay_();
    for (auto* presentation : presentations_)
    {
        if (presentation->priority == UiPriority::System)
        {
            presentation->view.backRunSelfChilds();
            presentation->view.drawSelfChilds();
        }
    }
    RunNode::present();
    if (auto* top = owner(); top && driver_.focused()) top->wake.offer(true);
}
