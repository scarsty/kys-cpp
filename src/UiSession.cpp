#include "UiSession.h"
#include "PointerInput.h"
#include "UiFlow.h"
#include "Widget.h"
#include <algorithm>
#include <boost/cobalt/race.hpp>
#include <cassert>

UiSession::UiSession(Driver driver, std::chrono::steady_clock::duration animationInterval) :
    driver_(std::move(driver)),
    loop_(
        [this]
        {
            renderFrame();
        },
        animationInterval)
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
            // After each event traversal, yield so triggered actions resume before dispatching the next event.
            co_await boost::asio::post(boost::cobalt::use_op);
        } while (driver_.inputPending());
        co_await loop_.nextDisplayFrame();
    }
}

void UiSession::stop()
{
    // Let startup flows register waiters before handling any shutdown notice SDL sends before the first tick.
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
    ui_.detach(*this);
}

UiPresentation* UiSession::inputPresentation() const
{
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal && (*it)->priority_ == UiPriority::System)
        {
            return *it;
        }
    }
    for (auto it = presentations_.rbegin(); it != presentations_.rend(); ++it)
    {
        if ((*it)->inputOwnership_ == UiInputOwnership::Modal)
        {
            return *it;
        }
    }
    return nullptr;
}

Widget* UiSession::inputOwner() const
{
    const auto* presentation = inputPresentation();
    return presentation ? &presentation->view_ : nullptr;
}

Widget* UiSession::interactiveView() const
{
    const auto* presentation = inputPresentation();
    if (!windowInteractive_ || !presentation || !inputCutoff_)
    {
        return nullptr;
    }
    auto& view = presentation->view_;
    return view.action_scope_ && !view.action_scope_->busy() ? &view : nullptr;
}

bool UiSession::ownsInput(const Widget& view) const
{
    return inputOwner() == &view;
}

void UiSession::cancelInputGestures()
{
    Widget::cancelPointerCapture();
    driver_.rejectHeldInput();
    PointerInput::instance().rejectActiveTouchContacts();
    if (auto* owner = inputOwner())
    {
        owner->navigation_repeat_.reset();
    }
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
    }
    Widget::invalidatePointerOwnership();
    driver_.rejectHeldInput();
    inputCutoff_.reset();
    Widget::input_root_ = windowInteractive_ ? inputOwner() : nullptr;
    if (auto* owner = Widget::input_root_)
    {
        owner->resetPointerState();
    }
    updateTextInput();
}

void UiSession::attach(UiPresentation& presentation)
{
    assert(!Widget::input_dispatch_);
    assert(!presentation.view_.parent());
    assert(std::ranges::none_of(presentations_, [&](const auto* other)
        {
            return &other->view_ == &presentation.view_;
        }));
    const auto* previous = inputPresentation();
    presentation.view_.visible_ = true;
    presentations_.push_back(&presentation);
    if (inputPresentation() != previous)
    {
        inputTransition();
    }
}

void UiSession::detach(UiPresentation& presentation)
{
    assert(!Widget::input_dispatch_);
    const auto* previous = inputPresentation();
    if (textInputTarget_ && presentation.view_.containsPointerTarget(textInputTarget_))
        endTextInput();
    const auto found = std::ranges::find(presentations_, &presentation);
    assert(found != presentations_.end());
    presentations_.erase(found);
    if (inputPresentation() != previous)
    {
        inputTransition();
        driver_.modalDismissed();
    }
}

void UiSession::renderFrame()
{
    if (auto* input = interactiveView())
    {
        input->repeatNavigation();
    }
    auto& drawing = drawing_;
    drawing.clear();
    for (const auto priority : { UiPriority::Content, UiPriority::System })
    {
        for (auto* screen : presentations_)
        {
            if (screen->priority_ == priority)
            {
                drawing.push_back(screen);
            }
        }
    }
    std::size_t begin{ };
    for (std::size_t index = 0; index < drawing.size(); ++index)
    {
        drawing[index]->view_.layoutSelfChilds();
        if (drawing[index]->view_.backgroundPolicy() == UiBackground::None)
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
        auto& view = drawing[index]->view_;
        if (!view.getVisible())
        {
            continue;
        }
        view.drawBackground();
        if (index >= foreground)
        {
            if (view.dim_background_)
            {
                driver_.drawScrim();
            }
            view.drawSelfChilds();
        }
    }
    for (std::size_t index = foreground; index < drawing.size(); ++index)
    {
        auto& view = drawing[index]->view_;
        if (view.getVisible())
        {
            view.drawTopmostOverlay();
        }
    }
    if (auto* input = inputOwner(); windowInteractive_ && input)
    {
        input->updateActionHover(PointerInput::instance().logicalPointerUiPosition());
    }
    driver_.present();
    if (!inputCutoff_ && inputOwner())
    {
        inputCutoff_ = driver_.inputTime();
    }
    for (std::size_t index = foreground; index < drawing.size(); ++index)
    {
        auto* screen = drawing[index];
        if (!screen->presented_ && screen->view_.getVisible())
        {
            screen->presented_ = true;
            screen->firstPresentation_.notify();
        }
    }
    updateTextInput();
}

UiTask<void> UiPresentation::presented()
{
    if (!presented_)
    {
        co_await firstPresentation_.wait();
    }
}

void UiSession::dispatchInput()
{
    auto* owner = inputOwner();
    const bool interactive = interactiveView() != nullptr;
    {
        Widget::InputDispatch dispatch;
        driver_.dispatchInput(*this, owner, interactive, inputCutoff_.value_or(0));
    }
    updateTextInput();
}

void UiSession::requestShutdown()
{
    shutdownRequested_.offer(true);
}

void UiSession::updateTextInput()
{
    auto* owner = interactiveView();
    auto* target = owner ? owner->textInputTarget() : nullptr;
    const auto area = target ? target->textInputArea() : std::nullopt;
    if (target == textInputTarget_ && area == textInputArea_)
    {
        return;
    }
    endTextInput();
    textInputTarget_ = target;
    if (target) target->text_input_session_ = this;
    textInputArea_ = area;
    if (area) driver_.textInput(area);
}

void UiSession::endTextInput()
{
    if (!textInputTarget_) return;
    auto* previous = std::exchange(textInputTarget_, nullptr);
    previous->text_input_session_ = nullptr;
    textInputArea_.reset();
    previous->onTextInputEnded();
    driver_.textInput(std::nullopt);
}

void UiSession::requestClose()
{
    closeRequests_.offer({ gameNavigation_ });
}

UiTask<UiSession::CloseRequest> UiSession::waitForCloseRequest()
{
    co_return co_await closeRequests_.wait();
}
