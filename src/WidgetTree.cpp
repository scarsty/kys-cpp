#include "UiFlow.h"
#include "UiFocus.h"
#include "Widget.h"
#include <cassert>

double Widget::global_prev_present_ticks_ = 0;
double Widget::refresh_interval_ = 16.666666;
int Widget::render_message_ = 0;
void Widget::treeChanged()
{
    for (auto* view = this; view; view = view->parent_)
    {
        ++view->tree_revision_;
    }
}

void Widget::dispatchInput(EngineEvent& event)
{
    InputDispatch dispatch(action_scope_ ? action_scope_ : dispatch_scope_);
    action_hover_keyboard_ = true;
    navigation_repeat_.observe(event, Engine::getTicks());
    dispatchFocusedInput(event);
}

Widget* Widget::pointer_capture_{ };
PointerIdentity Widget::pointer_capture_identity_{ };

Widget::~Widget()
{
    cancelPointerCaptureForSubtree(this);
    clearChilds();
}

// 添加子节点
Widget& Widget::addChild(std::unique_ptr<Widget> element)
{
    assert(!input_dispatch_depth_ && "Change controls in a screen action, outside input dispatch");
    treeChanged();
    assert(element.get() != this && !element->parent_);
    for (auto* ancestor = parent_; ancestor; ancestor = ancestor->parent_)
    {
        assert(ancestor != element.get());
    }
    element->parent_ = this;
    element->setTag(childs_.size());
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
    assert(!input_dispatch_depth_ && "Change controls in a screen action, outside input dispatch");
    const auto found = std::ranges::find(childs_, &element,
                                         [](const auto& child)
                                         {
                                             return child.get();
                                         });
    assert(found != childs_.end());
    treeChanged();
    cancelPointerCaptureForSubtree(&element);
    const auto index = found - childs_.begin();
    element.parent_ = nullptr;
    childs_.erase(found);
    if (active_child_ == index)
        active_child_ = -1;
    else if (active_child_ > index)
        --active_child_;
    for (std::size_t i = index; i < childs_.size(); ++i)
        childs_[i]->setTag(i);
}

void Widget::clearChilds()
{
    assert(!input_dispatch_depth_ && "Change controls in a screen action, outside input dispatch");
    treeChanged();
    for (const auto& child : childs_)
    {
        cancelPointerCaptureForSubtree(child.get());
        child->parent_ = nullptr;
    }
    childs_.clear();
    active_child_ = -1;
}

void Widget::resetInteraction()
{
    onPresentation();
    for (const auto& child : childs_)
    {
        child->resetInteraction();
    }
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
void Widget::setPosition(int x, int y)
{
    for (const auto& c : childs_)
    {
        c->setPosition(c->x_ + x - x_, c->y_ + y - y_);
    }
    x_ = x;
    y_ = y;
}

void Widget::setAllChildState(int s)
{
    for (const auto& c : childs_)
    {
        c->state_ = s;
    }
}

void Widget::setAllChildVisible(bool v)
{
    for (const auto& c : childs_)
    {
        c->setVisible(v);
    }
}

void Widget::forceActiveChild()
{
    for (int i = 0; i < childs_.size(); i++)
    {
        childs_[i]->setState(NodeNormal);
        if (i == active_child_)
        {
            childs_[i]->setState(NodePass);
        }
    }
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

void Widget::setVisible(bool visible)
{
    if (!visible && visible_)
    {
        cancelPointerCaptureForSubtree(this);
    }
    visible_ = visible;
}

void Widget::invalidatePointerOwnership()
{
    PointerInput::instance().rejectActiveTouchContacts();
    cancelPointerCapture();
    if (auto* owner = input_root_)
    {
        owner->onPointerInputReset();
    }
}

void Widget::cancelPointerCapture()
{
    auto captured = pointer_capture_;
    if (!captured)
    {
        pointer_capture_ = nullptr;
        return;
    }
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

void Widget::cancelPointerCaptureForSubtree(const Widget* subtree)
{
    auto captured = pointer_capture_;
    const bool targetCaptureInvalidated = pointerCaptureInvalidationNeeded(
        static_cast<bool>(captured),
        captured && subtree->containsPointerTarget(captured));
    if (targetCaptureInvalidated)
    {
        const bool rejectContacts = pointerCaptureContactRejectionNeeded(pointer_capture_identity_.source);
        cancelPointerCapture();
        if (rejectContacts)
        {
            PointerInput::instance().rejectActiveTouchContacts();
        }
    }
}

void Widget::setEnabled(bool enabled)
{
    if (!enabled && enabled_)
        cancelPointerCaptureForSubtree(this);
    enabled_ = enabled;
}

void Widget::focus()
{
    for (auto *child = this; child->parent_; child = child->parent_)
        child->parent_->active_child_ = child->tag_;
}

bool Widget::navigateFocus(UiNavigation navigation)
{
    const auto available = [this](int i)
    {
        return childs_[i]->visible_ && childs_[i]->enabled_;
    };
    if (navigation.action == UiNavigation::Next || navigation.action == UiNavigation::Previous)
    {
        active_child_ = nextUiFocus(active_child_, getChildCount(), navigation.step(), available);
    }
    else if (navigation.dx() || navigation.dy())
    {
        active_child_ = spatialUiFocus(
            active_child_, getChildCount(), navigation, [this](int i)
            {
                return childs_[i]->bounds();
            },
            available);
    }
    else
    {
        return false;
    }
    return true;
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
    if (!visible_ && !full_window_)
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
    InputDispatch dispatch(action_scope_ ? action_scope_ : dispatch_scope_);
    if (event.phase == PointerPhase::Motion || event.phase == PointerPhase::ButtonDown)
    {
        action_hover_keyboard_ = false;
    }
    const PointerIdentity identity{ event.source, event.pointerId, event.button };
    if (event.source == PointerSource::Mouse && event.button == SDL_BUTTON_RIGHT
        && event.phase == PointerPhase::ButtonUp)
    {
        if (!activateBinding(dismiss_action_))
        {
            onContextMenu();
        }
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
                cancelPointerCapture();
            }
        }
        return;
    }

    if (auto captured = pointer_capture_)
    {
        if (!captured->visible_ || !containsPointerTarget(captured))
        {
            cancelPointerCapture();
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

void Widget::onToggleFullscreen()
{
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
}

//画出自身和子节点
void Widget::drawSelfChilds(const std::function<void()>& scrim)
{
    if (visible_)
    {
        drawBackground();
        if (dark_)
        {
            //画上一层半透明黑，用于某些UI
            scrim();
        }
        draw();
        for (const auto& c : childs_)
        {
            if (c->visible_)
            {
                c->drawSelfChilds(scrim);
            }
        }
    }
}

Widget* Widget::focusedChild()
{
    if (active_child_ >= 0 && active_child_ < childs_.size())
    {
        return childs_[active_child_].get();
    }
    return nullptr;
}

bool Widget::dispatchFocusedInput(EngineEvent &event, bool repeated)
{
    if ((!visible_ && !full_window_) || !enabled_)
    {
        state_ = NodeNormal;
        return false;
    }
    if (auto* child = focusedChild(); child && child->dispatchFocusedInput(event, repeated))
    {
        return true;
    }
    checkSelfState(event);
    if (auto navigation = uiNavigation(event, navigationKeys()))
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
            if (event.key.key == key && activateBinding(binding))
                return true;
        }
    }
    if (onEvent(event))
    {
        return true;
    }
    if (isPressOK(event))
    {
        return confirmInput();
    }
    if (isPressCancel(event))
    {
        return cancelInput();
    }
    if (isPressContextMenu(event))
    {
        return (action_scope_ && (activateBinding(context_action_) || activateBinding(dismiss_action_)))
            || onContextMenu();
    }
    return false;
}

void Widget::tickInputState()
{
    InputDispatch dispatch(action_scope_ ? action_scope_ : dispatch_scope_);
    if (!visible_)
    {
        return;
    }
    if (this == input_root_)
    {
        if (auto event = navigation_repeat_.poll(Engine::getTicks()))
            dispatchFocusedInput(*event, true);
    }
    if (auto* child = focusedChild())
    {
        child->tickInputState();
    }
    onInputStateTick();
}

void Widget::dispatchTextEvent(EngineEvent& event)
{
    InputDispatch dispatch(action_scope_ ? action_scope_ : dispatch_scope_);
    auto* target = textInputTarget();
    if (!target)
    {
        return;
    }
    target->onEvent(event);
    for (auto* owner = target->parent_; owner; owner = owner->parent_)
    {
        owner->onTextEdited();
        if (owner == this)
        {
            break;
        }
    }
}

Widget* Widget::textInputTarget()
{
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

bool Widget::activateBinding(const UiAction& action)
{
    return action && dispatch_scope_ && dispatch_scope_->accept(*this, action);
}

bool Widget::activate(UiAction action)
{
    return activateBinding(action);
}

bool Widget::confirmInput()
{
    if (!enabled_)
        return true;
    return click_action_ ? activateBinding(click_action_) : onConfirm();
}

bool Widget::cancelInput()
{
    return (action_scope_ && activateBinding(dismiss_action_)) || onCancel();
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
