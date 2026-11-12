#include "UiSession.h"
#include "UiFlow.h"
#include "Widget.h"
#include <algorithm>
#include <boost/cobalt/race.hpp>
#include <cassert>

UiSession::UiSession(Driver driver, std::chrono::steady_clock::duration interval) :
    driver_(std::move(driver)),
    loop_(
        [this]
        {
            renderFrame();
        },
        interval)
{
}

void UiSession::start(UiTask<void> application, UiTask<void> system)
{
    loop_.start(supervise(std::move(application), std::move(system)));
}

UiTask<void> UiSession::supervise(UiTask<void> application, UiTask<void> system)
{
    co_await boost::cobalt::left_race(shutdownRequested_.wait(), std::move(system), std::move(application), serveInput());
}

UiTask<void> UiSession::serveInput()
{
    for (;;)
    {
        do
        {
            dispatchInput();
            // 每筆事件的走訪結束後，讓動作先恢復，再分派下一筆。
            co_await boost::asio::post(boost::cobalt::use_op);
        } while (driver_.inputPending());
        co_await loop_.nextFrame();
    }
}

void UiSession::stop()
{
    // 啟動流程先取得等待者，再處理 SDL 在第一個 tick 前送來的結束通知。
    boost::asio::post(loop_.executor(), [this]
        {
            requestShutdown();
        });
    loop_.finish();
}

UiSession::~UiSession()
{
    stop();
    assert(presentations_.empty());
}

UiPresentation::UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input) :
    ui_(flow.session_),
    view_(view),
    inputOwnership_(input),
    priority_(flow.priority_)
{
    ui_.attach(*this);
}

UiPresentation::~UiPresentation()
{
    assert(state_.blocks == 0);
    ui_.detach(*this);
}

Widget* UiSession::inputOwner() const
{
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal && (*it)->priority_ == UiPriority::System)
        {
            return &(*it)->view_;
        }
    }
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal)
        {
            return &(*it)->view_;
        }
    }
    return nullptr;
}

bool UiSession::ownsInput(const Widget& view) const
{
    return inputOwner() == &view;
}

void UiSession::inputTransition()
{
    for (auto* presentation : presentations_)
    {
        if (auto scope = presentation->view_.action_scope_)
        {
            scope->hover({ });
        }
        presentation->view_.navigation_repeat_.reset();
        presentation->state_.active = false;
        presentation->state_.invalidateInput();
    }
    Widget::cancelPointerCapture();
    Widget::input_root_ = inputOwner();
    if (auto* owner = inputOwner())
    {
        owner->resetPointerState();
    }
    PointerInput::instance().rejectActiveTouchContacts();
    resetPrimaryPointer();
    updateTextInput();
}

void UiSession::attach(UiPresentation& presentation)
{
    assert(!Widget::input_dispatch_depth_);
    assert(!presentation.view_.parent());
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        presentation.view_.resetInteraction();
    }
    presentation.view_.visible_ = true;
    presentations_.push_back(&presentation);
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        inputTransition();
    }
}

void UiSession::detach(UiPresentation& presentation)
{
    assert(!Widget::input_dispatch_depth_);
    Widget::cancelPointerCaptureForSubtree(&presentation.view_);
    const auto found = std::ranges::find(presentations_, &presentation);
    assert(found != presentations_.end());
    presentations_.erase(found);
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        inputTransition();
    }
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        if (auto* owner = inputOwner())
        {
            owner->resetPointerState();
        }
        driver_.modalDismissed();
    }
}

void UiSession::renderFrame()
{
    auto* input = inputOwner();
    for (auto* screen : presentations_)
    {
        const auto scope = screen->view_.action_scope_;
        if (windowInteractive_ && &screen->view_ == input && screen->inputOwnership_ == UiInputOwnership::Modal
            && screen->state_.acceptsInput() && (!scope || !scope->busy()))
        {
            const auto revision = input->interactionRevision();
            input->tickInputState();
            if (input->interactionRevision() != revision)
            {
                screen->state_.invalidateInput();
                Widget::cancelPointerCapture();
            }
        }
    }
    std::vector<UiPresentation*> drawing;
    for (const auto priority : { UiPriority::Content, UiPriority::System })
    {
        for (auto* screen : presentations_)
        {
            if (screen->priority_ == priority)
            {
                const auto previous = std::ranges::find_if(drawing,
                    [screen](const auto* other)
                    {
                        return &other->view_ == &screen->view_;
                    });
                if (previous != drawing.end())
                {
                    drawing.erase(previous);
                }
                drawing.push_back(screen);
            }
        }
    }
    std::size_t begin{ };
    for (std::size_t index = 0; index < drawing.size(); ++index)
    {
        drawing[index]->view_.layoutSelfChilds();
        if (drawing[index]->view_.full_window_)
        {
            begin = index;
        }
    }
    std::size_t foreground = begin;
    for (std::size_t index = begin; index < drawing.size(); ++index)
    {
        if (drawing[index]->inputOwnership_ == UiInputOwnership::Modal
            && drawing[index]->view_.backgroundPolicy() == UiBackground::SceneOnly)
        {
            foreground = index;
        }
    }
    for (std::size_t index = begin; index < drawing.size(); ++index)
    {
        if (index < foreground)
        {
            drawing[index]->view_.drawBackground();
        }
        else
        {
            drawing[index]->view_.drawSelfChilds(driver_.drawScrim);
        }
    }
    for (std::size_t index = foreground; index < drawing.size(); ++index)
    {
        drawing[index]->view_.drawTopmostOverlay();
    }
    if (windowInteractive_ && input)
    {
        input->updateActionHover(PointerInput::instance().logicalPointerUiPosition());
    }
    updateTextInput();
    driver_.present();
    for (auto* screen : presentations_)
    {
        screen->state_.presented = true;
        screen->state_.active = screen->inputOwnership_ == UiInputOwnership::Modal && &screen->view_ == input;
    }
}

UiTask<void> UiPresentation::presented()
{
    while (!state_.presented)
    {
        co_await ui_.loop_.nextFrame();
    }
}

void UiSession::dispatchInput()
{
    auto* owner = inputOwner();
    UiPresentation* current{ };
    for (auto* presentation : presentations_)
    {
        if (presentation->inputOwnership_ == UiInputOwnership::Modal && &presentation->view_ == owner)
        {
            current = presentation;
        }
    }
    auto* state = current ? &current->state_ : nullptr;
    const auto scope = owner ? owner->action_scope_ : nullptr;
    const bool busy = scope && scope->busy();
    if (state && busy && state->input == UiPresentationState::Input::Ready)
    {
        state->invalidateInput();
    }
    bool acquired{ };
    if (windowInteractive_ && state && !busy && !state->blocks && state->input == UiPresentationState::Input::Acquire)
    {
        Widget::cancelPointerCaptureForSubtree(owner);
        owner->resetPointerState();
        driver_.acquireInput();
        state->input = UiPresentationState::Input::Release;
        state->presented = false;
        acquired = true;
    }
    const bool interactive = windowInteractive_ && state && !busy && state->acceptsInput();
    const auto revision = owner ? owner->interactionRevision() : std::pair<std::uint64_t, std::uint64_t>{ };
    {
        Widget::InputDispatch dispatch(scope);
        driver_.dispatchInput(owner, interactive, state ? state->ingressCutoff : 0);
    }
    updateTextInput();
    if (state && owner->interactionRevision() != revision)
    {
        state->invalidateInput();
        Widget::cancelPointerCapture();
    }
    if (windowInteractive_ && !acquired && !busy && state && state->input == UiPresentationState::Input::Release
        && state->presented && !state->blocks && owner == inputOwner() && !driver_.inputPending()
        && driver_.activationsReleased())
    {
        state->input = UiPresentationState::Input::Ready;
        state->ingressCutoff = driver_.inputTime();
    }
}

void UiSession::requestShutdown()
{
    shutdownRequested_.offer(true);
}

void UiSession::updateTextInput()
{
    Widget* target{ };
    const auto* owner = inputOwner();
    for (const auto* screen : presentations_)
    {
        const auto scope = screen->view_.action_scope_;
        if (&screen->view_ == owner && screen->inputOwnership_ == UiInputOwnership::Modal && windowInteractive_
            && screen->state_.acceptsInput() && (!scope || !scope->busy()))
        {
            target = screen->view_.textInputTarget();
        }
    }
    const auto area = target ? target->textInputArea() : std::nullopt;
    const bool sameArea = (!area && !textInputArea_)
        || (area && textInputArea_ && area->x == textInputArea_->x && area->y == textInputArea_->y
            && area->w == textInputArea_->w && area->h == textInputArea_->h);
    if (target == textInputTarget_ && sameArea)
    {
        return;
    }
    textInputTarget_ = target;
    textInputArea_ = area;
    driver_.textInput(area);
}

void UiSession::toggleFullscreen()
{
    driver_.toggleFullscreen();
    if (auto* owner = inputOwner())
    {
        owner->onToggleFullscreen();
    }
}
