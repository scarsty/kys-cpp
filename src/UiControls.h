#pragma once

#include "UiFocus.h"
#include "UiRegion.h"

// 焦點容器使用視覺子項作為唯一順序，不另存控制項索引或焦點旗標。
class UiFocusGroup : public Widget
{
public:
    explicit UiFocusGroup(UiFocusDirection direction = UiFocusDirection::Spatial)
    {
        setFocusNavigation(direction);
    }
};

class UiToggle : public UiRegion
{
public:
    UiToggle()
    {
        onClick(*this, [this](const UiFlow&) -> UiTask<void>
            {
                value_ = !value_;
                notifyValueChanged();
                return boost::cobalt::noop{ };
            });
    }

    bool value() const
    {
        return value_;
    }

    void setValue(bool value)
    {
        value_ = value;
    }

private:
    bool value_{ };
};

// 單一選項欄位：確認或方向鍵循環切換，與滑桿使用相同的變更操作。
class UiChoice : public UiRegion
{
public:
    explicit UiChoice(int count) : count_(count)
    {
        assert(count > 0);
        onClick(*this, [this](const UiFlow&) -> UiTask<void>
            {
                step(1);
                return boost::cobalt::noop{ };
            });
    }

    int value() const
    {
        return selected_;
    }

    void select(int selected)
    {
        assert(selected >= 0 && selected < count_);
        selected_ = selected;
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
        const int next = (selected_ + count_ + delta) % count_;
        if (next == selected_)
        {
            return;
        }
        selected_ = next;
        notifyValueChanged();
    }

    int count_;
    int selected_{ };
};

class UiSlider : public UiRegion
{
public:
    UiSlider()
    {
        onClick(*this, [](const UiFlow&) -> UiTask<void>
            {
                return boost::cobalt::noop{ };
            });
    }

    void layoutTrack(SDL_Rect row, int trackX, int trackWidth)
    {
        assert(trackWidth > 0);
        setFrame(row);
        trackX_ = trackX;
        trackWidth_ = trackWidth;
    }

    int value() const
    {
        return value_;
    }

    void setValue(int value)
    {
        value_ = std::clamp(value, 0, 100);
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (!navigation.dx())
        {
            return false;
        }
        edit(value_ + navigation.dx() * 5);
        return true;
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        if (event.phase == PointerPhase::Cancel)
        {
            onPointerInputReset();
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
        return UiRegion::onPointerEvent(event);
    }

    void onPointerInputReset() override
    {
        dragging_ = false;
        UiRegion::onPointerInputReset();
    }

private:
    void editFromPointer(float x)
    {
        edit(int(std::lround((x - trackX_) * 100 / trackWidth_)));
    }

    void edit(int value)
    {
        value = std::clamp(value, 0, 100);
        if (value_ == value)
        {
            return;
        }
        value_ = value;
        notifyValueChanged();
    }

    int value_{ };
    int trackX_{ };
    int trackWidth_{ };
    bool dragging_{ };
};
