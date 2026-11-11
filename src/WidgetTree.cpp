#include "UiFlow.h"
#include "Widget.h"
#include <cassert>

double Widget::global_prev_present_ticks_ = 0;
double Widget::refresh_interval_ = 16.666666;
int Widget::render_message_ = 0;
uint64_t Widget::input_dispatch_revision_ = 0;
unsigned Widget::traversal_depth_{ };
std::vector<std::shared_ptr<Widget>> Widget::retired_widgets_;

Widget::Traversal::Traversal()
{
    ++traversal_depth_;
}
Widget::Traversal::~Traversal()
{
    if (--traversal_depth_)
    {
        return;
    }
    auto retired = std::move(retired_widgets_);
    retired_widgets_.clear();
}

void Widget::treeChanged()
{
    ++input_dispatch_revision_;
    for (auto* view = this; view; view = view->parent_)
    {
        ++view->tree_revision_;
    }
}

void Widget::dispatchInput(EngineEvent& event)
{
    Traversal traversal;
    action_hover_keyboard_ = true;
    navigation_repeat_.observe(event, Engine::getTicks());
    dispatchFocusedInput(event);
}

Widget* Widget::pointer_capture_{ };
PointerIdentity Widget::pointer_capture_identity_{ };
Widget* Widget::pointer_activation_owner_{ };
PointerActivationSequence Widget::pointer_activation_sequence_;

Widget::~Widget()
{
    cancelPointerCaptureForSubtree(this);
    clearChilds();
}

//添加子节点
void Widget::addChild(std::shared_ptr<Widget> element)
{
    treeChanged();
    assert(element.get() != this && !element->parent_);
    for (auto* ancestor = parent_; ancestor; ancestor = ancestor->parent_)
    {
        assert(ancestor != element.get());
    }
    element->parent_ = this;
    element->setTag(childs_.size());
    childs_.push_back(element);
}

//添加节点并同时设置子节点的位置
void Widget::addChild(std::shared_ptr<Widget> element, int x, int y)
{
    addChild(element);
    element->setPosition(x_ + x, y_ + y);
}

//移除某个节点
void Widget::removeChild(std::shared_ptr<Widget> element)
{
    Traversal traversal;
    treeChanged();
    for (int i = 0; i < childs_.size(); i++)
    {
        if (childs_[i] == element)
        {
            element->parent_ = nullptr;
            retired_widgets_.push_back(element);
            childs_.erase(childs_.begin() + i);
            if (active_child_ == i)
            {
                active_child_ = -1;
            }
            else if (active_child_ > i)
            {
                --active_child_;
            }
            for (std::size_t index = i; index < childs_.size(); ++index)
            {
                childs_[index]->setTag(index);
            }
            cancelPointerCaptureForSubtree(element.get());
            break;
        }
    }
}

//清除子节点
void Widget::clearChilds()
{
    Traversal traversal;
    treeChanged();
    auto children = std::move(childs_);
    childs_.clear();
    active_child_ = -1;
    for (const auto& child : children)
    {
        child->parent_ = nullptr;
        retired_widgets_.push_back(child);
    }
    for (const auto& child : children)
    {
        cancelPointerCaptureForSubtree(child.get());
    }
}

void Widget::replaceChild(std::size_t index, std::shared_ptr<Widget> child)
{
    Traversal traversal;
    treeChanged();
    const auto previous = childs_.at(index);
    if (previous == child)
    {
        return;
    }
    assert(child.get() != this && !child->parent_);
    for (auto* ancestor = parent_; ancestor; ancestor = ancestor->parent_)
    {
        assert(ancestor != child.get());
    }
    previous->parent_ = nullptr;
    retired_widgets_.push_back(previous);
    child->parent_ = this;
    child->setTag(index);
    childs_[index] = std::move(child);
    cancelPointerCaptureForSubtree(previous.get());
}

void Widget::resetInteraction()
{
    Traversal traversal;
    current_frame_ = 0;
    onPresentation();
    const auto children = childs_;
    for (const auto& child : children)
    {
        if (child->parent_ == this)
        {
            child->resetInteraction();
        }
    }
}

void Widget::resetPointerState()
{
    Traversal traversal;
    onPointerInputReset();
    const auto children = childs_;
    for (const auto& child : children)
    {
        if (child->parent_ == this)
        {
            child->resetPointerState();
        }
    }
}

//设置位置，会改变子节点的位置
void Widget::setPosition(int x, int y)
{
    for (auto c : childs_)
    {
        c->setPosition(c->x_ + x - x_, c->y_ + y - y_);
    }
    x_ = x;
    y_ = y;
}

void Widget::setAllChildState(int s)
{
    for (auto c : childs_)
    {
        c->state_ = s;
    }
}

void Widget::setAllChildVisible(bool v)
{
    for (auto c : childs_)
    {
        c->setVisible(v);
    }
}

int Widget::findNextVisibleChild(int i0, Direct direct)
{
    if (direct == DIrectNone || childs_.size() == 0)
    {
        return i0;
    }
    auto current = getChild(i0);

    double min1 = 9999, min2 = 9999 * 10;
    int i1 = i0, i2 = i0;
    //1表示平行于按键方向上的距离，2表示垂直于按键方向上的距离
    for (int i = 0; i < childs_.size(); i++)
    {
        if (i == i0 || childs_[i]->visible_ == false)
        {
            continue;
        }
        auto c = childs_[i];
        int dis1, dis2;
        double deg;
        switch (direct)
        {
        case DirectLeft:
            dis1 = current->x_ - c->x_;
            dis2 = abs(c->y_ - current->y_);
            break;
        case DirectUp:
            dis1 = current->y_ - c->y_;
            dis2 = abs(c->x_ - current->x_);
            break;
        case DirectRight:
            dis1 = c->x_ - current->x_;
            dis2 = abs(c->y_ - current->y_);
            break;
        case DirectDown:
            dis1 = c->y_ - current->y_;
            dis2 = abs(c->x_ - current->x_);
            break;
        default:
            break;
        }
        if (dis1 <= 0)
        {
            continue;
        }
        deg = atan2(dis2, dis1) * 180 / 3.14159265;
        //LOG("{} {} {} \n", dis1, dis2, deg);
        if (dis1 < min1 && deg < 15)
        {
            min1 = dis1;
            i1 = i;
        }
        if (dis1 + deg * 20 < min2)
        {
            min2 = dis1 + deg * 20;
            i1 = i;
        }
    }
    if (i1 != i0)
    {
        return i1;
    }
    return i2;
}

int Widget::findFristVisibleChild()
{
    for (int i = 0; i < childs_.size(); i++)
    {
        if (childs_[i]->visible_)
        {
            return i;
        }
    }
    return -1;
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
    ++input_dispatch_revision_;
}

void Widget::cancelPointerCapture()
{
    Traversal traversal;
    cancelPointerActivationCapture();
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
    const auto dispatchRevision = input_dispatch_revision_;
    captured->onPointerEvent(cancel);
    if (auto* owner = input_root_; owner && dispatchRevision == input_dispatch_revision_)
    {
        owner->bubblePointerEventPath(captured, cancel);
    }
}

void Widget::cancelPointerActivationCapture()
{
    pointer_activation_owner_ = nullptr;
    pointer_activation_sequence_.reset();
}

void Widget::cancelPointerCaptureForSubtree(const Widget* subtree)
{
    auto captured = pointer_capture_;
    const bool targetCaptureInvalidated = pointerCaptureInvalidationNeeded(
        static_cast<bool>(captured),
        captured && subtree->containsPointerTarget(captured));
    auto activationOwner = pointer_activation_owner_;
    const bool activationCaptureInvalidated = activationOwner
        && subtree->containsPointerTarget(activationOwner);
    if (targetCaptureInvalidated || activationCaptureInvalidated)
    {
        const auto activationIdentity = pointer_activation_sequence_.identity();
        const bool rejectContacts = (targetCaptureInvalidated
                                     && pointerCaptureContactRejectionNeeded(pointer_capture_identity_.source))
            || (activationCaptureInvalidated && activationIdentity
                && pointerCaptureContactRejectionNeeded(activationIdentity->source));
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
            NodePress :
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

bool Widget::collectPointerTargetPath(
    Widget* target,
    std::vector<Widget*>& path)
{
    if (this == target)
    {
        path.push_back(this);
        return true;
    }
    for (auto& child : childs_)
    {
        if (child->collectPointerTargetPath(target, path))
        {
            path.push_back(this);
            return true;
        }
    }
    return false;
}

std::optional<Widget::RoutedPointerEvent> Widget::routePointerEventToAncestors(
    Widget* target,
    const PointerEvent& event)
{
    std::vector<Widget*> path;
    const bool found = collectPointerTargetPath(target, path);
    assert(found);
    const auto dispatchRevision = input_dispatch_revision_;
    const auto routed = routePointerEventPath(path.size(), [&](std::size_t index) {
        const auto result = path[index]->enabled_ ? path[index]->onPointerEvent(event) : PointerResult::Handled;
        return dispatchRevision != input_dispatch_revision_ ? PointerResult::Handled : result;
    });
    if (!routed)
    {
        return std::nullopt;
    }
    return RoutedPointerEvent{ path[routed->first], routed->second };
}

bool Widget::notifyPointerActivationPath(Widget* target)
{
    std::vector<Widget*> path;
    const bool found = collectPointerTargetPath(target, path);
    assert(found);
    const auto dispatchRevision = input_dispatch_revision_;
    for (auto* control : path)
    {
        if (control->confirmInput() || dispatchRevision != input_dispatch_revision_)
        {
            return true;
        }
    }
    return false;
}

bool Widget::bubblePointerEventPath(Widget* target, const PointerEvent& event)
{
    std::vector<Widget*> path;
    if (!collectPointerTargetPath(target, path))
    {
        return false;
    }
    const auto dispatchRevision = input_dispatch_revision_;
    for (std::size_t index = 1; index < path.size(); ++index)
    {
        path[index]->onPointerEvent(event);
        if (dispatchRevision != input_dispatch_revision_)
        {
            break;
        }
    }
    return true;
}

bool Widget::containsPointerTarget(Widget* target) const
{
    if (target == this)
    {
        return true;
    }
    for (const auto& child : childs_)
    {
        if (child->containsPointerTarget(target))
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
    Traversal traversal;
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

    if (event.phase == PointerPhase::Motion
        && !pointer_capture_
        && !pointer_activation_sequence_.active())
    {
        clearPointerHoverSelfChilds();
    }

    if (pointer_activation_sequence_.active())
    {
        auto activationOwner = pointer_activation_owner_;
        if (!activationOwner
            || activationOwner != this
            || !activationOwner->visible_
            || !containsPointerTarget(activationOwner))
        {
            cancelPointerActivationCapture();
        }
        else
        {
            const auto action = pointer_activation_sequence_.process(event);
            if (action == PointerActivationAction::Hold)
            {
                return;
            }
            if (action == PointerActivationAction::Activate)
            {
                pointer_activation_owner_ = nullptr;
                activationOwner->confirmInput();
                return;
            }
            if (action == PointerActivationAction::Cancel)
            {
                pointer_activation_owner_ = nullptr;
                return;
            }
        }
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
        else if (pointerActivationSequenceShouldStart(
                     pointerActivationScope(),
                     event,
                     routed.has_value()))
        {
            const bool started = pointer_activation_sequence_.start(event);
            assert(started);
            pointer_activation_owner_ = this;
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
            const auto dispatchRevision = input_dispatch_revision_;
            const auto result = captured->onPointerEvent(event);
            if (dispatchRevision == input_dispatch_revision_)
            {
                bubblePointerEventPath(captured, event);
            }
            if (event.phase == PointerPhase::ButtonUp || event.phase == PointerPhase::Cancel)
            {
                pointer_capture_ = nullptr;
                if (dispatchRevision == input_dispatch_revision_ && result == PointerResult::Released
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
    const auto dispatchRevision = input_dispatch_revision_;
    target->onPointerEvent(event);
    if (dispatchRevision == input_dispatch_revision_)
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
    ++input_dispatch_revision_;
}

void Widget::layoutSelfChilds()
{
    Traversal traversal;
    if (!visible_)
    {
        return;
    }
    layout();
    const auto children = childs_;
    for (const auto& child : children)
    {
        if (child->parent_ == this)
        {
            child->layoutSelfChilds();
        }
    }
}

//画出自身和子节点
void Widget::drawSelfChilds(const std::function<void()>& scrim)
{
    Traversal traversal;
    if (visible_)
    {
        drawBackground();
        if (dark_)
        {
            //画上一层半透明黑，用于某些UI
            scrim();
        }
        draw();
        const auto children = childs_;
        for (const auto& c : children)
        {
            if (c->parent_ == this && c->visible_)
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
    const auto dispatchRevision = input_dispatch_revision_;
    bool handled{ };
    if (auto* child = focusedChild())
    {
        handled = child->dispatchFocusedInput(event, repeated);
    }
    if (dispatchRevision != input_dispatch_revision_)
    {
        return true;
    }
    checkSelfState(event);
    if (auto navigation = uiNavigation(event, navigationKeys()))
    {
        navigation->repeated = navigation->repeated || repeated;
        if (handled || onNavigate(*navigation))
        {
            return true;
        }
    }
    if (dispatchRevision != input_dispatch_revision_)
    {
        return true;
    }
    if (!handled && event.type == EVENT_KEY_UP)
    {
        for (const auto &[key, binding] : shortcuts_)
        {
            if (event.key.key == key && activateBinding(binding))
                return true;
        }
    }
    onEvent(event);
    if (dispatchRevision != input_dispatch_revision_)
    {
        return true;
    }
    if (!handled)
    {
        if (isPressOK(event))
        {
            handled = confirmInput();
        }
        else if (isPressCancel(event))
        {
            handled = cancelInput();
        }
        else if (isPressContextMenu(event))
        {
            handled =
                (!action_scope_.expired() && (activateBinding(context_action_) || activateBinding(dismiss_action_))) ||
                onContextMenu();
        }
    }
    return handled;
}

void Widget::tickInputState()
{
    Traversal traversal;
    if (!visible_)
    {
        return;
    }
    const auto dispatchRevision = input_dispatch_revision_;
    if (this == input_root_)
    {
        if (auto event = navigation_repeat_.poll(Engine::getTicks()))
            dispatchFocusedInput(*event, true);
    }
    if (dispatchRevision != input_dispatch_revision_)
        return;
    if (auto* child = focusedChild())
    {
        child->tickInputState();
    }
    if (dispatchRevision == input_dispatch_revision_)
    {
        onInputStateTick();
    }
}

void Widget::dispatchTextEvent(EngineEvent& event)
{
    Traversal traversal;
    auto* target = textInputTarget();
    if (!target)
    {
        return;
    }
    const auto dispatchRevision = input_dispatch_revision_;
    target->onEvent(event);
    if (dispatchRevision != input_dispatch_revision_)
    {
        return;
    }
    for (auto* owner = target->parent_; owner; owner = owner->parent_)
    {
        owner->onTextEdited();
        if (owner == this || dispatchRevision != input_dispatch_revision_)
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

void Widget::backRunSelfChilds()
{
    Traversal traversal;
    const auto children = childs_;
    for (const auto& child : children)
    {
        if (child->parent_ != this)
        {
            continue;
        }
        child->backRunSelfChilds();
        if (child->stay_frame_ > 0 && child->current_frame_ > child->stay_frame_)
        {
            removeChild(child);
        }
    }
    backRun();
    current_frame_++;    //此处统计帧数
}

//检测事件

//获取子节点的状态
int Widget::checkChildState()
{
    int r = -1;
    for (int i = 0; i < getChildCount(); i++)
    {
        if (getChild(i)->getState() != NodeNormal)
        {
            r = i;
        }
    }
    return r;
}

void Widget::checkSelfState(EngineEvent& e)
{
    if ((e.type == EVENT_KEY_DOWN || e.type == EVENT_KEY_UP) && (e.key.key == K_RETURN || e.key.key == K_SPACE))
    {
        //按下键盘的空格或者回车时，将pass的按键改为press
        if (state_ == NodePass)
        {
            state_ = NodePress;
        }
    }
    if ((e.type == EVENT_GAMEPAD_BUTTON_DOWN || e.type == EVENT_GAMEPAD_BUTTON_UP) && e.gbutton.button == GAMEPAD_BUTTON_SOUTH)
    {
        if (state_ == NodePass)
        {
            state_ = NodePress;
        }
    }
}

void Widget::onClick(Widget &target, UiAction action)
{
    target.click_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onHover(Widget &target, UiAction action)
{
    target.hover_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onChange(Widget &target, UiAction action)
{
    target.change_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::notifyChanged()
{
    auto scope = actionScope();
    if (!scope)
        return;
    for (auto *target = this; target; target = target->parent_)
    {
        const auto &binding = target->change_action_;
        if (binding && !binding->lifetime.expired() && scope == binding->owner->actionScope())
        {
            scope->change(binding);
            return;
        }
    }
}

void Widget::onDismiss(UiAction action)
{
    dismiss_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onContextMenu(UiAction action)
{
    context_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onUpdate(UiAction action)
{
    update_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onOpen(UiAction action)
{
    open_action_ = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
}

void Widget::onShortcut(Keycode key, UiAction action)
{
    auto binding = std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action));
    for (auto &[registeredKey, registeredBinding] : shortcuts_)
    {
        if (registeredKey == key)
        {
            registeredBinding = std::move(binding);
            return;
        }
    }
    shortcuts_.emplace_back(key, std::move(binding));
}

std::shared_ptr<UiActionScope> Widget::actionScope() const
{
    for (auto *view = this; view; view = view->parent_)
    {
        if (auto scope = view->action_scope_.lock())
        {
            return scope;
        }
    }
    return {};
}

std::vector<std::shared_ptr<Widget>> Widget::retainActionOwner()
{
    std::vector<std::shared_ptr<Widget>> owners;
    for (auto *view = this; view; view = view->parent_)
    {
        if (auto owner = view->weak_from_this().lock())
        {
            owners.push_back(std::move(owner));
        }
    }
    return owners;
}

bool Widget::activateBinding(const std::shared_ptr<UiActionBinding> &binding)
{
    if (!binding || binding->lifetime.expired())
    {
        return false;
    }
    auto scope = actionScope();
    // 擁有者已離開此畫面時，舊控制項的註冊不再有效。
    return scope && scope == binding->owner->actionScope() && scope->accept(binding);
}

bool Widget::activate(UiAction action)
{
    return activateBinding(std::make_shared<UiActionBinding>(this, action_lifetime_, std::move(action)));
}

bool Widget::confirmInput()
{
    if (!enabled_)
        return true;
    if (click_action_ && !click_action_->lifetime.expired())
    {
        return activateBinding(click_action_);
    }
    return onConfirm();
}

bool Widget::cancelInput()
{
    return (!action_scope_.expired() && activateBinding(dismiss_action_)) || onCancel();
}

void Widget::updateActionHover(SDL_FPoint point)
{
    auto scope = actionScope();
    if (!scope)
    {
        return;
    }
    auto *target = this;
    if (action_hover_keyboard_)
    {
        while (auto *child = target->focusedChild())
        {
            if (!child->visible_)
            {
                break;
            }
            target = child;
        }
    }
    else
    {
        target = findPointerTarget(point);
    }
    std::shared_ptr<UiActionBinding> binding;
    for (; target; target = target->parent_)
    {
        if (target->hover_action_ && !target->hover_action_->lifetime.expired() &&
            target->hover_action_->owner->actionScope() == scope)
        {
            binding = target->hover_action_;
            break;
        }
    }
    scope->hover(std::move(binding));
}
