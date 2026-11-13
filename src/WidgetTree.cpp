#include "UiFlow.h"
#include "UiFocus.h"
#include "Widget.h"
#include <cassert>

double Widget::global_prev_present_ticks_ = 0;
double Widget::refresh_interval_ = 16.666666;
int Widget::render_message_ = 0;
void Widget::dispatchInput(EngineEvent& event)
{
    InputDispatch dispatch;
    action_hover_keyboard_ = true;
    navigation_repeat_.observe(event, Engine::getTicks());
    dispatchFocusedInput(event);
}

Widget* Widget::pointer_capture_{ };
PointerIdentity Widget::pointer_capture_identity_{ };

Widget::~Widget()
{
    if (text_input_session_)
        text_input_session_->endTextInput();
    cancelPointerCaptureForSubtree(this);
    clearChilds();
}

// 添加子节点
Widget& Widget::addChild(std::unique_ptr<Widget> element)
{
    assert(!input_dispatch_ && "Change controls in a screen action, outside input dispatch");
    assert(element.get() != this && !element->parent_);
    for (auto* ancestor = parent_; ancestor; ancestor = ancestor->parent_)
    {
        assert(ancestor != element.get());
    }
    element->parent_ = this;
    childs_.push_back(std::move(element));
    return *childs_.back();
}

// 添加节点并同时设置子节点的位置
Widget& Widget::addChild(std::unique_ptr<Widget> element, int x, int y)
{
    auto& child = addChild(std::move(element));
    child.setPosition(x_ + x, y_ + y);
    return child;
}

void Widget::removeChild(Widget& element)
{
    assert(!input_dispatch_ && "Change controls in a screen action, outside input dispatch");
    const auto found = std::ranges::find(childs_, &element,
                                         [](const auto& child)
                                         {
                                             return child.get();
                                         });
    assert(found != childs_.end());
    cancelPointerCaptureForSubtree(&element);
    if (focused_child_ == &element)
    {
        focused_child_ = nullptr;
    }
    element.parent_ = nullptr;
    childs_.erase(found);
}

void Widget::clearChilds()
{
    assert(!input_dispatch_ && "Change controls in a screen action, outside input dispatch");
    focused_child_ = nullptr;
    for (const auto& child : childs_)
    {
        cancelPointerCaptureForSubtree(child.get());
        child->parent_ = nullptr;
    }
    childs_.clear();
}

void Widget::resetPointerState()
{
    onPointerInputReset();
    for (const auto& child : childs_)
    {
        child->resetPointerState();
    }
}

//设置位置，会改变子节点的位置
void Widget::setPositionImpl(int x, int y)
{
    for (const auto& c : childs_)
    {
        c->setPosition(c->x_ + x - x_, c->y_ + y - y_);
    }
    x_ = x;
    y_ = y;
}

//检测

bool Widget::isPressOK(EngineEvent& e)
{
    bool ret = (e.type == EVENT_KEY_UP && (e.key.key == K_RETURN || e.key.key == K_SPACE))
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_SOUTH);
    return ret;
}

bool Widget::isPressCancel(EngineEvent& e)
{
    bool ret = (e.type == EVENT_KEY_UP && e.key.key == K_ESCAPE)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_EAST);
    return ret;
}

bool Widget::isPressContextMenu(EngineEvent& e)
{
    return PointerInput::instance().isApplicationContextMenuEvent(e);
}

void Widget::setVisibleImpl(bool visible)
{
    if (!visible && visible_)
    {
        cancelPointerCaptureForSubtree(this, UiDecision::CaptureHidden);
    }
    visible_ = visible;
}

void Widget::invalidatePointerOwnership()
{
    PointerInput::instance().rejectActiveTouchContacts();
    cancelPointerCapture(UiDecision::CaptureLayoutChanged);
    if (auto* owner = input_root_)
    {
        owner->onPointerInputReset();
    }
}

void Widget::cancelPointerCapture(UiDecision reason)
{
    auto captured = pointer_capture_;
    if (!captured)
    {
        pointer_capture_ = nullptr;
        return;
    }
    UiDiagnostics::record(reason, captured);
    pointer_capture_ = nullptr;
    PointerEvent cancel;
    cancel.phase = PointerPhase::Cancel;
    cancel.source = pointer_capture_identity_.source;
    cancel.pointerId = pointer_capture_identity_.pointerId;
    cancel.button = pointer_capture_identity_.button;
    cancel.uiPosition = PointerInput::instance().logicalPointerUiPosition();
    captured->onPointerEvent(cancel);
    if (auto* owner = input_root_; owner)
    {
        owner->bubblePointerEventPath(captured, cancel);
    }
}

void Widget::cancelPointerCaptureForSubtree(const Widget* subtree, UiDecision reason)
{
    auto captured = pointer_capture_;
    const bool targetCaptureInvalidated = pointerCaptureInvalidationNeeded(
        static_cast<bool>(captured),
        captured && subtree->containsPointerTarget(captured));
    if (targetCaptureInvalidated)
    {
        const bool rejectContacts = pointerCaptureContactRejectionNeeded(pointer_capture_identity_.source);
        cancelPointerCapture(reason);
        if (rejectContacts)
        {
            PointerInput::instance().rejectActiveTouchContacts();
        }
    }
}

void Widget::setEnabledImpl(bool enabled)
{
    if (!enabled && enabled_)
        cancelPointerCaptureForSubtree(this, UiDecision::CaptureDisabled);
    enabled_ = enabled;
}

void Widget::focus()
{
    for (auto *child = this; child->parent_; child = child->parent_)
        child->parent_->focused_child_ = child;
}

bool Widget::navigateFocus(UiNavigation navigation)
{
    if (childs_.empty())
    {
        return false;
    }
    if (focus_direction_ && *focus_direction_ != UiFocusDirection::Spatial)
    {
        if ((*focus_direction_ == UiFocusDirection::Vertical && navigation.dy())
            || (*focus_direction_ == UiFocusDirection::Horizontal && navigation.dx()))
        {
            navigation.action = navigation.step() < 0 ? UiNavigation::Previous : UiNavigation::Next;
        }
        else if (navigation.action != UiNavigation::Next && navigation.action != UiNavigation::Previous)
        {
            return false;
        }
    }
    const auto available = [this](int i)
    {
        return childs_[i]->visible_ && childs_[i]->enabled_;
    };
    if (navigation.action == UiNavigation::Next || navigation.action == UiNavigation::Previous)
    {
        focusChild(nextUiFocus(focusedIndex(), getChildCount(), navigation.step(), available));
    }
    else if (navigation.dx() || navigation.dy())
    {
        focusChild(spatialUiFocus(
            focusedIndex(), getChildCount(), navigation, [this](int i)
            {
                return childs_[i]->bounds();
            },
            available));
    }
    else
    {
        return false;
    }
    return true;
}

bool Widget::onNavigate(UiNavigation navigation)
{
    return focus_direction_ && navigateFocus(navigation);
}

bool Widget::hasKeyboardFocus() const
{
    auto *root = input_root_;
    if (!root || !root->action_hover_keyboard_)
        return false;
    for (auto *target = root; target; target = target->focusedChild())
    {
        if (!target->visible_ || !target->enabled_)
            return false;
        if (target == this)
            return true;
    }
    return false;
}

Widget::PointerResult Widget::onPointerEvent(const PointerEvent& event)
{
    if (focus_direction_)
    {
        return PointerResult::Ignored;
    }
    if (event.phase == PointerPhase::Motion)
    {
        state_ = inSideUi(event.uiPosition.x, event.uiPosition.y) ? NodePass : NodeNormal;
        return state_ == NodePass ? PointerResult::Handled : PointerResult::Ignored;
    }
    if (event.button == SDL_BUTTON_LEFT && event.phase == PointerPhase::ButtonDown
        && inSideUi(event.uiPosition.x, event.uiPosition.y))
    {
        focus();
        state_ = NodePress;
        return PointerResult::Captured;
    }
    if (event.button == SDL_BUTTON_LEFT
        && (event.phase == PointerPhase::ButtonUp || event.phase == PointerPhase::Cancel))
    {
        state_ = event.phase == PointerPhase::ButtonUp
                && inSideUi(event.uiPosition.x, event.uiPosition.y) ?
            NodePass :
            NodeNormal;
        return PointerResult::Released;
    }
    return PointerResult::Ignored;
}

Widget* Widget::findPointerTarget(SDL_FPoint uiPoint)
{
    if (!visible_)
    {
        return nullptr;
    }
    if (!enabled_)
        return inSideUi(uiPoint.x, uiPoint.y) ? this : nullptr;
    for (int i = static_cast<int>(childs_.size()) - 1; i >= 0; --i)
    {
        if (auto target = childs_[i]->findPointerTarget(uiPoint))
        {
            return target;
        }
    }
    if (inSideUi(uiPoint.x, uiPoint.y))
    {
        return this;
    }
    return nullptr;
}

std::optional<Widget::RoutedPointerEvent> Widget::routePointerEventToAncestors(
    Widget* target,
    const PointerEvent& event)
{
    assert(containsPointerTarget(target));
    for (auto* control = target;; control = control->parent_)
    {
        if (!control->enabled_ && event.phase == PointerPhase::ButtonDown)
            UiDiagnostics::record(UiDecision::DisabledControl, control);
        const auto result = control->enabled_ ? control->onPointerEvent(event) : PointerResult::Handled;
        if (result != PointerResult::Ignored)
        {
            return RoutedPointerEvent{ control, result };
        }
        if (control == this)
        {
            return std::nullopt;
        }
    }
}

void Widget::notifyPointerActivationPath(Widget* target)
{
    assert(containsPointerTarget(target));
    for (auto* control = target;; control = control->parent_)
    {
        if (control->confirmInput() || control == this)
        {
            return;
        }
    }
}

void Widget::bubblePointerEventPath(Widget* target, const PointerEvent& event)
{
    if (!containsPointerTarget(target))
    {
        return;
    }
    for (auto* control = target; control != this;)
    {
        control = control->parent_;
        if (control->onPointerEvent(event) != PointerResult::Ignored)
        {
            break;
        }
    }
}

bool Widget::containsPointerTarget(const Widget* target) const
{
    for (auto* control = target; control; control = control->parent_)
    {
        if (control == this)
        {
            return true;
        }
    }
    return false;
}

void Widget::clearPointerHoverSelfChilds()
{
    for (auto& child : childs_)
    {
        child->clearPointerHoverSelfChilds();
    }
    if (state_ == NodePass)
    {
        state_ = NodeNormal;
    }
}

void Widget::dispatchPointerEvent(PointerEvent event)
{
    InputDispatch dispatch;
    if (event.phase == PointerPhase::Motion || event.phase == PointerPhase::ButtonDown)
    {
        action_hover_keyboard_ = false;
    }
    const PointerIdentity identity{ event.source, event.pointerId, event.button };
    if (event.source == PointerSource::Mouse && event.button == SDL_BUTTON_RIGHT
        && event.phase == PointerPhase::ButtonUp)
    {
        dispatchAction(context_action_);
        return;
    }

    if (event.phase == PointerPhase::Motion && !pointer_capture_)
    {
        clearPointerHoverSelfChilds();
    }

    if (event.phase == PointerPhase::ButtonDown)
    {
        auto target = findPointerTarget(event.uiPosition);
        if (!target)
        {
            target = this;
        }
        const auto routed = routePointerEventToAncestors(target, event);
        if (routed && routed->result == PointerResult::Captured)
        {
            pointer_capture_ = routed->target;
            pointer_capture_identity_ = identity;
            bubblePointerEventPath(routed->target, event);
            if (!routed->target->visible_
                || !containsPointerTarget(routed->target))
            {
                cancelPointerCapture(UiDecision::CaptureInvalid);
            }
        }
        return;
    }

    if (auto captured = pointer_capture_)
    {
        if (!captured->visible_ || !containsPointerTarget(captured))
        {
            cancelPointerCapture(UiDecision::CaptureInvalid);
            return;
        }
        if (pointer_capture_identity_.source == identity.source
            && pointer_capture_identity_.pointerId == identity.pointerId
            && (event.phase == PointerPhase::Motion || pointer_capture_identity_.button == identity.button))
        {
            const auto result = captured->onPointerEvent(event);
            if (result == PointerResult::Ignored)
            {
                bubblePointerEventPath(captured, event);
            }
            if (event.phase == PointerPhase::ButtonUp || event.phase == PointerPhase::Cancel)
            {
                pointer_capture_ = nullptr;
                if (result == PointerResult::Released
                    && event.phase == PointerPhase::ButtonUp
                    && captured->inSideUi(event.uiPosition.x, event.uiPosition.y))
                {
                    notifyPointerActivationPath(captured);
                }
            }
            return;
        }
    }

    if (event.phase == PointerPhase::Wheel)
    {
        auto target = findPointerTarget(event.uiPosition);
        if (!target)
        {
            target = this;
        }
        routePointerEventToAncestors(target, event);
        return;
    }

    auto target = findPointerTarget(event.uiPosition);
    if (!target)
    {
        target = this;
    }
    if (target->onPointerEvent(event) == PointerResult::Ignored)
    {
        bubblePointerEventPath(target, event);
    }
    return;
}

void Widget::resetPointerInputForSystemTransition()
{
    cancelPointerCapture();
    PointerInput::instance().resetTouchState();
    if (auto* owner = input_root_)
    {
        owner->onPointerInputReset();
    }
}

void Widget::layoutSelfChilds()
{
    if (!visible_)
    {
        return;
    }
    layout();
    for (const auto& child : childs_)
    {
        child->layoutSelfChilds();
    }
    if (focus_direction_ && (!focused_child_ || !focused_child_->visible_ || !focused_child_->enabled_))
    {
        focused_child_ = nullptr;
        navigateFocus({ UiNavigation::Next });
    }
}

//画出自身和子节点
void Widget::drawSelfChilds()
{
    if (visible_)
    {
        draw();
        for (const auto& c : childs_)
        {
            if (c->visible_)
            {
                c->drawBackground();
                c->drawSelfChilds();
            }
        }
    }
}

bool Widget::dispatchFocusedInput(EngineEvent &event, bool repeated)
{
    if (!visible_ || !enabled_)
    {
        if (!enabled_) UiDiagnostics::record(UiDecision::DisabledControl, this);
        state_ = NodeNormal;
        return false;
    }
    // 文字輸入先處理 IME 按鍵，避免焦點在確認按鈕時將候選字提交成對話框操作。
    const bool textInput = textInputArea().has_value();
    if (textInput && onEvent(event)) return true;
    if (auto* child = focusedChild(); child && child->dispatchFocusedInput(event, repeated))
    {
        return true;
    }
    checkSelfState(event);
    if (auto navigation = uiNavigation(event, navigation_keys_))
    {
        navigation->repeated = navigation->repeated || repeated;
        if (onNavigate(*navigation))
        {
            return true;
        }
    }
    if (event.type == EVENT_KEY_UP)
    {
        for (const auto& [key, binding] : shortcuts_)
        {
            if (event.key.key == key && dispatchAction(binding))
            {
                return true;
            }
        }
    }
    if (!textInput && onEvent(event))
    {
        return true;
    }
    if (isPressOK(event))
    {
        return confirmInput();
    }
    if (isPressCancel(event))
    {
        return dispatchAction(dismiss_action_);
    }
    if (isPressContextMenu(event))
    {
        return dispatchAction(context_action_);
    }
    return false;
}

void Widget::repeatNavigation()
{
    InputDispatch dispatch;
    if (auto event = navigation_repeat_.poll(Engine::getTicks()))
    {
        dispatchFocusedInput(*event, true);
    }
}

void Widget::dispatchTextEvent(EngineEvent& event)
{
    InputDispatch dispatch;
    auto* target = textInputTarget();
    if (!target)
    {
        return;
    }
    target->onEvent(event);
}

Widget* Widget::textInputTarget()
{
    if (!visible_ || !enabled_) return nullptr;
    if (textInputArea())
    {
        return this;
    }
    if (auto* child = focusedChild(); child && child->visible_)
    {
        return child->textInputTarget();
    }
    return nullptr;
}

void Widget::checkSelfState(EngineEvent& e)
{
    if ((e.type == EVENT_KEY_DOWN || e.type == EVENT_KEY_UP) && (e.key.key == K_RETURN || e.key.key == K_SPACE))
    {
        //按下键盘的空格或者回车时，将pass的按键改为press
        if (state_ == NodePass || state_ == NodePress)
        {
            state_ = e.type == EVENT_KEY_DOWN ? NodePress : NodePass;
        }
    }
    if ((e.type == EVENT_GAMEPAD_BUTTON_DOWN || e.type == EVENT_GAMEPAD_BUTTON_UP) && e.gbutton.button == GAMEPAD_BUTTON_SOUTH)
    {
        if (state_ == NodePass || state_ == NodePress)
        {
            state_ = e.type == EVENT_GAMEPAD_BUTTON_DOWN ? NodePress : NodePass;
        }
    }
}

void Widget::onClick(Widget& target, UiAction action)
{
    target.click_action_ = std::move(action);
}

void Widget::onHover(Widget& target, UiAction action)
{
    static std::uint64_t nextId{};
    target.hover_action_ = {++nextId, std::move(action)};
}

void Widget::onDismiss(UiAction action)
{
    dismiss_action_ = std::move(action);
}
void Widget::onContextMenu(UiAction action)
{
    context_action_ = std::move(action);
}

void Widget::onBack(UiAction action)
{
    onDismiss(action);
    onContextMenu(std::move(action));
}

void Widget::onOpen(UiAction action)
{
    open_action_ = std::move(action);
}

void Widget::onShortcut(Keycode key, UiAction action)
{
    for (auto& [registeredKey, registeredAction] : shortcuts_)
    {
        if (registeredKey == key)
        {
            registeredAction = std::move(action);
            return;
        }
    }
    shortcuts_.emplace_back(key, std::move(action));
}

bool Widget::dispatchAction(const UiAction& action)
{
    if (!action)
    {
        return false;
    }
    activate(action);
    return true;
}

bool Widget::activate(const UiAction& action)
{
    auto* screen = this;
    while (screen->parent_)
    {
        screen = screen->parent_;
    }
    return action && screen->action_scope_ && screen->action_scope_->accept(action);
}

bool Widget::confirmInput()
{
    return !enabled_ || dispatchAction(click_action_);
}

Widget* Widget::hoverTarget(SDL_FPoint point)
{
    auto* target = this;
    if (action_hover_keyboard_)
    {
        while (auto* child = target->focusedChild())
        {
            if (!child->visible_ || !child->enabled_)
                break;
            target = child;
        }
    }
    else
        target = findPointerTarget(point);
    return target;
}

void Widget::updateActionHover(SDL_FPoint point)
{
    if (!action_scope_)
    {
        return;
    }
    auto* target = hoverTarget(point);
    for (; target; target = target->parent_)
    {
        if (target->hover_action_.invoke)
        {
            action_scope_->hover(target->hover_action_);
            return;
        }
    }
    action_scope_->hover({});
}

bool Widget::actionRunning() const
{
    return action_scope_ && action_scope_->busy();
}

void Widget::notifyValueChanged()
{
    for (auto* owner = parent_; owner; owner = owner->parent_)
    {
        owner->onValueChanged();
    }
}
