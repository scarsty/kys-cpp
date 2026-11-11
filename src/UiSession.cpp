#include "UiSession.h"
#include "UiFlow.h"
#include "Widget.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <asio/deferred.hpp>
#include <asio/experimental/parallel_group.hpp>

UiSession::UiSession(Driver driver, std::chrono::steady_clock::duration interval) : driver_(std::move(driver)), loop_([this]
                                                                                                                      {
                                                                                                                          renderFrame();
                                                                                                                      },
                                                                                                                      [this]
                                                                                                                      {
                                                                                                                          dispatchInput();
                                                                                                                      },
                                                                                                                      interval)
{
}

void UiSession::run(UiTask<void> application, UiTask<void> system)
{
    loop_.run(supervise(std::move(application), std::move(system)));
}

UiTask<void> UiSession::supervise(UiTask<void> application, UiTask<void> system)
{
    const auto executor = co_await asio::this_coro::executor;
    // 任一流程結束便取消另一個；群組等待兩者完成解構後才恢復此協程。
    const auto [order, systemError, applicationError]
        = co_await asio::experimental::make_parallel_group(
              asio::co_spawn(executor, std::move(system), asio::deferred),
              asio::co_spawn(executor, std::move(application), asio::deferred))
              .async_wait(asio::experimental::wait_for_one(), asio::use_awaitable);

    const std::array errors{ systemError, applicationError };
    for (const auto index : order)
    {
        if (!errors[index])
        {
            continue;
        }
        try
        {
            std::rethrow_exception(errors[index]);
        } catch (const asio::system_error& error)
        {
            const bool expectedCancellation
                = error.code() == asio::error::operation_aborted && (shutdown_ || index != order.front());
            if (!expectedCancellation)
            {
                throw;
            }
        }
    }
    if (order.front() == 0 && !shutdown_)
    {
        throw std::logic_error("System service exited");
    }
}

UiSession::~UiSession()
{
    assert(presentations_.empty());
}

UiPresentation::UiPresentation(UiFlow& flow, Widget& view, UiInputOwnership input) :
    ui_(flow.session_), view_(&view), inputOwnership_(input), priority_(flow.priority_)
{
    ui_.attach(*this);
}

void UiPresentation::decisionAccepted()
{
    ++Widget::input_dispatch_revision_;
}

UiPresentation::UiPresentation(UiPresentation&& other) noexcept :
    ui_(other.ui_),
    view_(other.view_),
    inputOwnership_(other.inputOwnership_),
    priority_(other.priority_),
    state_(std::move(other.state_))
{
    const auto found = std::ranges::find(ui_.presentations_, &other);
    assert(found != ui_.presentations_.end());
    *found = this;
    other.attached_ = false;
}

UiPresentation::~UiPresentation()
{
    if (attached_)
    {
        ui_.detach(*this);
    }
}

Widget* UiSession::inputOwner() const
{
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal && (*it)->priority_ == UiPriority::System)
        {
            return (*it)->view_;
        }
    }
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal)
        {
            return (*it)->view_;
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
        if (auto scope = presentation->view_->action_scope_.lock())
        {
            scope->hover({ });
        }
        presentation->view_->navigation_repeat_.reset();
        presentation->state_->armed = false;
        presentation->state_->active = false;
        ++presentation->state_->generation;
        presentation->state_->presented = false;
        presentation->state_->rearm = presentation->state_->waiting;
        presentation->state_->acquiring = false;
        presentation->state_->tickOnly = false;
    }
    Widget::cancelPointerCapture();
    Widget::input_root_ = inputOwner();
    if (auto* owner = inputOwner())
    {
        owner->resetPointerState();
    }
    PointerInput::instance().rejectActiveTouchContacts();
    resetPrimaryPointer();
    ++Widget::input_dispatch_revision_;
    updateTextInput();
}

void UiSession::attach(UiPresentation& presentation)
{
    assert(!presentation.view_->parent());
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        presentation.view_->resetInteraction();
    }
    presentation.view_->visible_ = true;
    presentations_.push_back(&presentation);
    if (presentation.inputOwnership_ == UiInputOwnership::Modal)
    {
        inputTransition();
    }
}

void UiSession::detach(UiPresentation& presentation)
{
    presentation.state_->live = false;
    if (auto cancel = presentation.state_->cancelWait)
    {
        cancel();
    }
    Widget::cancelPointerCaptureForSubtree(presentation.view_);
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
        if (windowInteractive_ && screen->view_ == input && screen->inputOwnership_ == UiInputOwnership::Modal
            && screen->state_->armed && !screen->state_->blocks)
        {
            const auto revision = input->interactionRevision();
            input->tickInputState();
            if (input->interactionRevision() != revision)
            {
                screen->state_->armed = false;
                screen->state_->presented = false;
                screen->state_->rearm = screen->state_->waiting;
                screen->state_->acquiring = false;
                screen->state_->tickOnly = false;
                ++screen->state_->generation;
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
                const auto previous = std::ranges::find(drawing, screen->view_, &UiPresentation::view_);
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
        drawing[index]->view_->backRunSelfChilds();
        drawing[index]->view_->layoutSelfChilds();
        if (drawing[index]->view_->full_window_)
        {
            begin = index;
        }
    }
    std::size_t foreground = begin;
    for (std::size_t index = begin; index < drawing.size(); ++index)
    {
        if (drawing[index]->inputOwnership_ == UiInputOwnership::Modal &&
            drawing[index]->view_->backgroundPolicy() == UiBackground::SceneOnly)
            foreground = index;
    }
    for (std::size_t index = begin; index < drawing.size(); ++index)
    {
        if (index < foreground)
            drawing[index]->view_->drawBackground();
        else
            drawing[index]->view_->drawSelfChilds(driver_.drawScrim);
    }
    for (std::size_t index = foreground; index < drawing.size(); ++index)
        drawing[index]->view_->drawTopmostOverlay();
    if (windowInteractive_ && input)
    {
        input->updateActionHover(PointerInput::instance().logicalPointerUiPosition());
    }
    updateTextInput();
    driver_.present();
    std::vector<std::function<void()>> frameWaits;
    for (auto* screen : presentations_)
    {
        screen->state_->presented = true;
        screen->state_->active = screen->inputOwnership_ == UiInputOwnership::Modal && screen->view_ == input;
        if (screen->state_->frameWait)
        {
            frameWaits.push_back(screen->state_->frameWait);
        }
    }
    for (const auto& notify : frameWaits)
    {
        notify();
    }
}

UiTask<void> UiPresentation::presented()
{
    const auto state = state_;
    while (!state->presented)
    {
        if (!state->live)
        {
            throw asio::system_error(asio::error::operation_aborted);
        }
        co_await ui_.loop_.nextFrame();
    }
}

void UiSession::dispatchInput()
{
    driver_.pumpEvents();
    auto* owner = inputOwner();
    UiPresentation* current{ };
    for (auto* presentation : presentations_)
    {
        if (presentation->inputOwnership_ == UiInputOwnership::Modal && presentation->view_ == owner)
        {
            current = presentation;
        }
    }
    const auto state = current ? current->state_ : std::shared_ptr<UiPresentationState>{ };
    bool acquired{ };
    if (windowInteractive_ && state && state->rearm && !state->acquiring)
    {
        Widget::cancelPointerCaptureForSubtree(owner);
        owner->resetPointerState();
        driver_.acquireInput();
        state->acquiring = true;
        acquired = true;
    }
    const bool interactive = windowInteractive_ && state && !state->blocks && state->presented
        && state->armed;
    const auto revision = owner ? owner->interactionRevision() : std::pair<std::uint64_t, std::uint64_t>{ };
    driver_.dispatchInput(owner, interactive, state ? state->ingressCutoff : 0);
    updateTextInput();
    if (state && state->live && owner->interactionRevision() != revision)
    {
        state->armed = false;
        state->presented = false;
        state->rearm = state->waiting;
        state->tickOnly = false;
        state->acquiring = false;
        ++state->generation;
        Widget::cancelPointerCapture();
    }
    if (windowInteractive_ && !acquired && state && state->live && state->rearm && state->presented && !state->blocks
        && owner == inputOwner() && !driver_.inputPending() && driver_.activationsReleased())
    {
        state->rearm = false;
        state->armed = true;
        ++state->generation;
        state->ingressCutoff = driver_.inputTime();
    }
}

void UiSession::requestShutdown()
{
    shutdown_ = true;
    if (const auto game = gameNavigation_.lock())
    {
        game->cancellation.emit(asio::cancellation_type::all);
    }
    loop_.cancel();
}

void UiSession::updateTextInput()
{
    Widget* target{ };
    const auto* owner = inputOwner();
    for (const auto* screen : presentations_)
    {
        if (screen->view_ == owner && screen->inputOwnership_ == UiInputOwnership::Modal && windowInteractive_
            && !screen->state_->blocks && screen->state_->armed)
        {
            target = screen->view_->textInputTarget();
        }
    }
    const auto area = target ? target->textInputArea() : std::nullopt;
    const bool sameArea = (!area && !textInputArea_) || (area && textInputArea_ && area->x == textInputArea_->x && area->y == textInputArea_->y && area->w == textInputArea_->w && area->h == textInputArea_->h);
    if (target == textInputTarget_ && sameArea)
    {
        return;
    }
    textInputTarget_ = target;
    textInputArea_ = area;
    driver_.textInput(area);
}
