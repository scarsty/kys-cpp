#include "UiDiagnostics.h"
#include "UiFlow.h"
#include <boost/core/demangle.hpp>
#include <format>
#include <typeinfo>

namespace
{
std::string typeName(const Widget& widget)
{
    auto name = boost::core::demangle(typeid(widget).name());
    int depth{ };
    for (auto i = name.size(); i > 1; --i)
    {
        if (name[i - 1] == '>')
        {
            ++depth;
        }
        if (name[i - 1] == '<')
        {
            --depth;
        }
        if (depth == 0 && name[i - 1] == ':' && name[i - 2] == ':')
        {
            name.erase(0, i);
            break;
        }
    }
    for (const std::string_view prefix : { "class ", "struct " })
    {
        if (name.starts_with(prefix))
        {
            name.erase(0, prefix.size());
        }
    }
    return name;
}
}    //namespace

UiDiagnostics::~UiDiagnostics()
{
    if (active_ == this)
    {
        active_ = nullptr;
    }
}

void UiDiagnostics::setEnabled(bool enabled)
{
    enabled_ = enabled;
    active_ = enabled ? this : nullptr;
    trace_.clear();
    previousOwner_ = enabled ? path(session_.inputOwner()) : std::string{ };
    selected_ = previousOwner_;
}

std::string UiDiagnostics::path(const Widget* widget) const
{
    if (!widget)
    {
        return "none";
    }
    std::string suffix;
    while (const auto* parent = widget->parent())
    {
        const auto& children = parent->getChilds();
        const auto found = std::ranges::find_if(children, [widget](const auto& child)
            {
                return child.get() == widget;
            });
        suffix = "/" + std::to_string(found - children.begin()) + suffix;
        widget = parent;
    }
    const auto found = std::ranges::find_if(session_.presentations_, [widget](const auto* presentation)
        {
            return &presentation->view_ == widget;
        });
    if (found == session_.presentations_.end())
    {
        return "detached/" + typeName(*widget) + suffix;
    }
    return std::format("[{}]{}{}", found - session_.presentations_.begin(), typeName(*widget), suffix);
}

void UiDiagnostics::record(UiDecision decision, const Widget* target, UiInputGate gate)
{
    if (!active_)
    {
        return;
    }
    auto& diagnostics = *active_;
    if (diagnostics.trace_.size() == 64)
    {
        diagnostics.trace_.pop_front();
    }
    diagnostics.trace_.push_back({ decision, gate, diagnostics.path(target) });
}

void UiDiagnostics::ownerChanged()
{
    if (!enabled_)
    {
        return;
    }
    auto next = path(session_.inputOwner());
    if (next == previousOwner_)
    {
        return;
    }
    record(UiDecision::OwnerChanged);
    trace_.back().target = previousOwner_ + " -> " + next;
    previousOwner_ = std::move(next);
}

UiDiagnostics::Snapshot UiDiagnostics::snapshot()
{
    Snapshot result;
    if (!enabled_)
    {
        return result;
    }
    auto* owner = session_.inputOwner();
    auto* focus = owner;
    while (focus && focus->focusedChild())
    {
        focus = focus->focusedChild();
    }
    auto* hit = owner ? owner->findPointerTarget(PointerInput::instance().logicalPointerUiPosition()) : nullptr;
    result.owner = path(owner);
    result.focus = path(focus);
    result.capture = path(Widget::pointer_capture_);
    result.hit = path(hit);
    result.gate = session_.inputGate(owner);
    if (Widget::pointer_capture_)
    {
        result.pointer = Widget::pointer_capture_identity_;
    }
    for (const auto priority : { UiPriority::Content, UiPriority::System })
    {
        for (const auto* presentation : session_.presentations_)
        {
            if (presentation->priority_ != priority)
            {
                continue;
            }
            auto& view = presentation->view_;
            const auto* scope = view.action_scope_;
            result.presentations.push_back({ path(&view),
                priority == UiPriority::System, presentation->inputOwnership_ == UiInputOwnership::Modal,
                presentation->presented_, scope && !scope->busy(), scope && scope->busy(),
                session_.inputGate(&view), scope ? scope->hovered_.id : 0 });
            auto visit = [&](this auto& self, const Widget& widget, bool ancestorsAvailable) -> void
            {
                std::string actions;
                if (widget.click_action_)
                {
                    actions += "click ";
                }
                if (widget.hover_action_.invoke)
                {
                    actions += "hover ";
                }
                if (widget.dismiss_action_)
                {
                    actions += "dismiss ";
                }
                if (widget.context_action_)
                {
                    actions += "context ";
                }
                if (widget.open_action_)
                {
                    actions += "open ";
                }
                if (!widget.shortcuts_.empty())
                {
                    actions += std::format("shortcuts({})", widget.shortcuts_.size());
                }
                result.controls.push_back({ path(&widget), typeName(widget), actions,
                    widget.bounds(), widget.visible_, widget.enabled_, ancestorsAvailable,
                    &widget == focus, &widget == Widget::pointer_capture_, &widget == hit });
                for (const auto& child : widget.childs_)
                {
                    self(*child, ancestorsAvailable && widget.visible_ && widget.enabled_);
                }
            };
            visit(view, true);
        }
    }
    if (std::ranges::none_of(result.controls, [this](const auto& control)
            {
                return control.path == selected_;
            }))
    {
        selected_.clear();
    }
    return result;
}

void UiDiagnostics::moveSelection(int step)
{
    const auto state = snapshot();
    if (state.controls.empty())
    {
        return;
    }
    const auto found = std::ranges::find(state.controls, selected_, &Control::path);
    int index = found == state.controls.end() ? 0 : int(found - state.controls.begin()) + step;
    index = std::clamp(index, 0, int(state.controls.size()) - 1);
    selected_ = state.controls[index].path;
}

bool UiDiagnostics::handleKey(const SDL_Event& event)
{
    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP)
    {
        return false;
    }
    const auto key = event.key.key;
    if (event.type == SDL_EVENT_KEY_UP && consumedKeys_.erase(key))
    {
        return true;
    }
    const bool toggle = key == SDLK_F10;
    const bool selection = enabled_ && (event.key.mod & SDL_KMOD_CTRL) && (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN);
    const bool bounds = enabled_ && key == SDLK_F9;
    if (!toggle && !selection && !bounds)
    {
        return false;
    }
    if (event.type == SDL_EVENT_KEY_DOWN)
    {
        consumedKeys_.insert(key);
        if (toggle)
        {
            if (!event.key.repeat)
            {
                setEnabled(!enabled_);
            }
        }
        else if (bounds)
        {
            if (!event.key.repeat)
            {
                showBounds_ = !showBounds_;
            }
        }
        else
        {
            moveSelection(key == SDLK_PAGEUP ? -1 : 1);
        }
    }
    return true;
}

const char* UiDiagnostics::gateName(UiInputGate gate)
{
    switch (gate)
    {
    case UiInputGate::Ready: return "ready";
    case UiInputGate::NoPresentation: return "no modal presentation";
    case UiInputGate::WindowInactive: return "window inactive";
    case UiInputGate::Covered: return "another presentation owns input";
    case UiInputGate::AwaitingPresentation: return "first presentation pending";
    case UiInputGate::NoActionScope: return "no action scope";
    case UiInputGate::Busy: return "foreground action busy";
    case UiInputGate::BeforeCutoff: return "event predates presentation";
    case UiInputGate::RejectedHold: return "held input rejected / unmatched release";
    }
    std::unreachable();
}

const char* UiDiagnostics::decisionName(UiDecision decision)
{
    switch (decision)
    {
    case UiDecision::OwnerChanged: return "Input owner changed";
    case UiDecision::InputRejected: return "Input rejected";
    case UiDecision::ActionRejected: return "Action rejected";
    case UiDecision::ActionAccepted: return "Action accepted";
    case UiDecision::DisabledControl: return "Disabled control blocked input";
    case UiDecision::CaptureCancelled: return "Capture cancelled";
    case UiDecision::CaptureRemoved: return "Capture cancelled: control removed";
    case UiDecision::CaptureHidden: return "Capture cancelled: control hidden";
    case UiDecision::CaptureDisabled: return "Capture cancelled: control disabled";
    case UiDecision::CaptureLayoutChanged: return "Capture cancelled: layout changed";
    case UiDecision::CaptureTransition: return "Capture cancelled: input transition";
    case UiDecision::CaptureInvalid: return "Capture cancelled: target invalid";
    }
    std::unreachable();
}
