#ifndef KYS_SRC_UI_CONTROLS_H
#define KYS_SRC_UI_CONTROLS_H

#include "UiFocus.h"
#include "UiRegion.h"
#include <functional>
#include <type_traits>

// Focus groups use visual child order as the single source of truth without storing separate indices or focus flags.
class UiFocusGroup : public Widget
{
public:
    explicit UiFocusGroup(UiFocusDirection direction = UiFocusDirection::Spatial)
    {
        setFocusNavigation(direction);
    }
};

// Orders dynamic controls in a container by layout order while preserving existing controls and interactions with matching IDs.
template <class Control>
class UiKeyedControls
{
public:
    using Key = typename Control::Key;

    explicit UiKeyedControls(Widget& owner, int first = 0) : owner_(owner), first_(first) { }

    void beginLayout() { next_ = first_; }

    template <class... Args>
    Control& place(Key key, UiRect frame, UiAction action, bool enabled, Args&&... args)
    {
        int index = first_;
        for (; index < owner_.getChildCount(); ++index)
        {
            if (child(index).key == key)
            {
                break;
            }
        }
        assert(index >= next_ && "Each control key must be unique within its group");
        if (index == owner_.getChildCount())
        {
            owner_.addChild<Control>(std::move(key), std::forward<Args>(args)...);
        }
        owner_.moveChildTo(index, next_);
        auto& control = child(next_++);
        control.setFrame(frame).setEnabled(enabled);
        control.onClick(std::move(action));
        return control;
    }

    void endLayout()
    {
        while (owner_.getChildCount() > next_)
        {
            owner_.removeChild(*owner_.getChild(owner_.getChildCount() - 1));
        }
    }

    Control* find(const Key& key) const
    {
        for (int index = first_; index < owner_.getChildCount(); ++index)
        {
            if (child(index).key == key)
            {
                return &child(index);
            }
        }
        return nullptr;
    }

private:
    Control& child(int index) const { return static_cast<Control&>(*owner_.getChild(index)); }

    Widget& owner_;
    int first_;
    int next_{ };
};

// Value editing is synchronous; only explicitly registered listeners receive updates instead of bubbling through the widget tree.
template <class Value>
class UiValueControl : public UiRegion
{
public:
    Value value() const { return value_; }

    template <class Handler>
    void onChange(Handler handler)
    {
        static_assert(std::is_void_v<std::invoke_result_t<Handler&, Value>>,
            "onChange edits values synchronously; use onClick for coroutine workflows");
        changed_ = std::move(handler);
    }

protected:
    explicit UiValueControl(Value value) : value_(value) { }

    void setValue(Value value)
    {
        if (value_ == value)
        {
            return;
        }
        value_ = value;
        if (changed_)
        {
            changed_(value);
        }
    }

private:
    Value value_;
    std::function<void(Value)> changed_;
};

class UiToggle : public UiValueControl<bool>
{
public:
    explicit UiToggle(bool value = false) : UiValueControl(value)
    {
        onClick([this]
            {
                setValue(!this->value());
            });
    }
};

// Single-choice field: confirm or directional keys cycle values, using the same change action as sliders.
class UiChoice : public UiValueControl<int>
{
public:
    explicit UiChoice(int count, int selected = 0) : UiValueControl(selected), count_(count)
    {
        assert(count > 0 && selected >= 0 && selected < count);
        onClick([this]
            {
                step(1);
            });
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (!navigation.dx())
        {
            return false;
        }
        step(navigation.dx());
        return true;
    }

private:
    void step(int delta)
    {
        setValue((value() + count_ + delta) % count_);
    }

    int count_;
};

class UiSlider : public UiValueControl<int>
{
public:
    explicit UiSlider(int value = 0) : UiValueControl(std::clamp(value, 0, 100))
    {
        setPointerBehavior(PointerBehavior::Gesture);
    }

    void layoutTrack(UiRect row, int trackX, int trackWidth)
    {
        assert(trackWidth > 0);
        setFrame(row);
        trackX_ = trackX;
        trackWidth_ = trackWidth;
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (!navigation.dx())
        {
            return false;
        }
        edit(value() + navigation.dx() * 5);
        return true;
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        if (event.phase == PointerPhase::Cancel)
        {
            dragging_ = false;
            return PointerResult::Handled;
        }
        if (event.button == SDL_BUTTON_LEFT && event.phase == PointerPhase::ButtonDown)
        {
            focus();
            dragging_ = true;
            editFromPointer(event.uiPosition.x);
            return PointerResult::Captured;
        }
        if (dragging_ && (event.phase == PointerPhase::Motion || (event.phase == PointerPhase::ButtonUp && event.button == SDL_BUTTON_LEFT)))
        {
            editFromPointer(event.uiPosition.x);
            if (event.phase == PointerPhase::ButtonUp)
            {
                dragging_ = false;
            }
            return PointerResult::Handled;
        }
        return PointerResult::Ignored;
    }

private:
    void editFromPointer(float x)
    {
        edit(int(std::lround((x - trackX_) * 100 / trackWidth_)));
    }

    void edit(int value)
    {
        setValue(std::clamp(value, 0, 100));
    }

    int trackX_{ };
    int trackWidth_{ };
    bool dragging_{ };
};

#endif // KYS_SRC_UI_CONTROLS_H
