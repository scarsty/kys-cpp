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
    if (!windowInteractive_ || !presentation || !presentation->presented_)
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
    cancelInputGestures();
    Widget::input_root_ = inputOwner();
    if (auto* presentation = inputPresentation())
    {
        presentation->presented_ = false;
        presentation->view_.resetPointerState();
    }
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
        driver_.modalDismissed();
    }
}

void UiSession::renderFrame()
{
    if (auto* input = interactiveView())
    {
        const auto revision = input->interactionRevision();
        input->tickInputState();
        if (input->interactionRevision() != revision)
        {
            Widget::cancelPointerCapture();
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
        if (index < foreground)
        {
            drawing[index]->view_.drawBackground();
        }
        else
        {
            auto& view = drawing[index]->view_;
            if (view.getVisible())
            {
                view.drawBackground();
                if (view.dim_background_)
                {
                    driver_.drawScrim();
                }
                view.drawSelfChilds();
            }
        }
    }
    for (std::size_t index = foreground; index < drawing.size(); ++index)
    {
        drawing[index]->view_.drawTopmostOverlay();
    }
    if (auto* input = inputOwner(); windowInteractive_ && input)
    {
        input->updateActionHover(PointerInput::instance().logicalPointerUiPosition());
    }
    updateTextInput();
    driver_.present();
    for (auto* screen : presentations_)
    {
        if (!screen->presented_)
        {
            screen->inputCutoff_ = driver_.inputTime();
            screen->presented_ = true;
        }
    }
}

UiTask<void> UiPresentation::presented()
{
    while (!presented_)
    {
        co_await ui_.loop_.nextFrame();
    }
}

void UiSession::dispatchInput()
{
    auto* owner = inputOwner();
    const auto* current = inputPresentation();
    const auto scope = owner ? owner->action_scope_ : nullptr;
    const bool interactive = interactiveView() != nullptr;
    const auto revision = owner ? owner->interactionRevision() : std::pair<std::uint64_t, std::uint64_t>{ };
    {
        Widget::InputDispatch dispatch(scope);
        driver_.dispatchInput(owner, interactive, current ? current->inputCutoff_ : 0);
    }
    updateTextInput();
    if (owner && owner->interactionRevision() != revision)
    {
        Widget::cancelPointerCapture();
    }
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
