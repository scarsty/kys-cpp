#include "UiSession.h"
#include "UiFlow.h"
#include "Widget.h"
#include <algorithm>
#include <cassert>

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

UiSession::~UiSession()
{
    assert(presentations_.empty());
}

UiPresentation::UiPresentation(UiSession& ui, Widget& view, bool draw, bool input, std::shared_ptr<Widget> owner, bool system) : ui_(ui), view_(&view), owner_(std::move(owner)), draw_(draw), input_(input), system_(system)
{
    state_->accepted = []
    {
        ++Widget::ownership_epoch_;
    };
    ui_.attach(*this);
}

UiPresentation::UiPresentation(UiPresentation&& other) noexcept
    : ui_(other.ui_),
      view_(other.view_),
      owner_(std::move(other.owner_)),
      draw_(other.draw_),
      input_(other.input_),
      system_(other.system_),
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

UiPresentation UiSession::show(std::shared_ptr<Widget> view)
{
    return { *this, *view, true, true, view };
}
UiPresentation UiSession::layer(std::shared_ptr<Widget> view)
{
    return { *this, *view, true, false, view };
}
UiPresentation UiSession::capture(std::shared_ptr<Widget> view)
{
    return { *this, *view, false, true, view };
}

UiPresentation UiSession::show(Widget& view)
{
    return { *this, view, true, true };
}
UiPresentation UiSession::layer(Widget& view)
{
    return { *this, view, true, false };
}
UiPresentation UiSession::capture(Widget& view)
{
    return { *this, view, false, true };
}

Widget* UiSession::inputOwner() const
{
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->input_ && (*it)->system_)
        {
            return (*it)->view_;
        }
    }
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->input_)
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
    ++Widget::ownership_epoch_;
    updateTextInput();
}

void UiSession::attach(UiPresentation& presentation)
{
    if (presentation.draw_)
    {
        assert(!presentation.view_->parent());
    }
    if (presentation.input_)
    {
        presentation.view_->resetInteraction();
    }
    presentation.view_->visible_ = true;
    presentations_.push_back(&presentation);
    if (presentation.input_)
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
    if (presentation.input_)
    {
        inputTransition();
    }
    if (presentation.input_)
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
        if (windowInteractive_ && screen->view_ == input && screen->input_ && screen->state_->armed && !screen->state_->blocks)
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
    for (const bool system : { false, true })
    {
        for (auto* screen : presentations_)
        {
            if (screen->draw_ && screen->system_ == system)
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
    for (const bool system : { false, true })
    {
        for (std::size_t index = begin; index < drawing.size(); ++index)
        {
            if (drawing[index]->system_ == system)
            {
                drawing[index]->view_->drawSelfChilds(driver_.drawScrim);
            }
        }
        for (std::size_t index = begin; index < drawing.size(); ++index)
        {
            if (drawing[index]->system_ == system)
            {
                drawing[index]->view_->drawTopmostOverlay();
            }
        }
        for (const auto& overlay : overlays_)
        {
            if (overlay.owner == input && std::ranges::any_of(presentations_, [&](const auto* screen)
                                                              {
                                                                  return screen->view_ == input && screen->system_ == system;
                                                              }))
            {
                overlay.draw();
            }
        }
    }
    updateTextInput();
    driver_.present();
    std::vector<std::function<void()>> frameWaits;
    for (auto* screen : presentations_)
    {
        screen->state_->presented = true;
        screen->state_->active = screen->input_ && screen->view_ == input;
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
        if (presentation->input_ && presentation->view_ == owner)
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

UiTask<void> UiSession::frames(int count, std::function<void()> overlay)
{
    const auto overlayCount = overlays_.size();
    if (overlay)
    {
        overlays_.push_back({ inputOwner(), std::move(overlay) });
    }
    UiScopeExit cleanup([&]
                        {
                            overlays_.resize(overlayCount);
                        });
    for (int i = 0; i < count; ++i)
    {
        co_await loop_.nextFrame();
    }
}

UiTask<void> UiSession::delay(std::chrono::steady_clock::duration duration)
{
    co_await loop_.delay(duration);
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

UiTask<void> UiSession::serveSystemRequests()
{
    UiFlow system(*this);
    system.system_ = true;
    for (;;)
    {
        const auto request = co_await uiAwaitOutput(systemRequests_);
        assert(driver_.systemPrompt);
        const int choice = co_await driver_.systemPrompt(system, !request.game.expired());
        if (choice == 1)
        {
            requestShutdown();
        }
        else if (choice == 2)
        {
            if (auto scope = request.game.lock())
            {
                scope->returnToTitle = true;
                scope->cancellation.emit(asio::cancellation_type::all);
            }
        }
    }
}

void UiSession::updateTextInput()
{
    Widget* target{ };
    const auto* owner = inputOwner();
    for (const auto* screen : presentations_)
    {
        if (screen->view_ == owner && screen->input_ && windowInteractive_ && !screen->state_->blocks
            && screen->state_->armed)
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
