#pragma once

#include "UiFocus.h"
#include "UiRegion.h"
#include <functional>
#include <type_traits>

// 焦點容器使用視覺子項作為唯一順序，不另存控制項索引或焦點旗標。
class UiFocusGroup : public Widget
{
public:
    explicit UiFocusGroup(UiFocusDirection direction = UiFocusDirection::Spatial)
    {
        setFocusNavigation(direction);
    }
};

// 值編輯是同步操作；只有明確註冊的監聽者收到更新，不沿 widget 樹傳遞。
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
        onClick(*this, [this]
            {
                setValue(!this->value());
            });
    }
};

// 單一選項欄位：確認或方向鍵循環切換，與滑桿使用相同的變更操作。
class UiChoice : public UiValueControl<int>
{
public:
    explicit UiChoice(int count, int selected = 0) : UiValueControl(selected), count_(count)
    {
        assert(count > 0 && selected >= 0 && selected < count);
        onClick(*this, [this]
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
