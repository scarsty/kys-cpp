#pragma once

#include "UiFocus.h"
#include "UiScrollArea.h"

// 等高選項的捲動與選取；拖曳結束不會同時提交選項。
class UiChoiceList : public UiScrollArea
{
  public:
    void layoutChoices(SDL_Rect frame, int count, int rowHeight)
    {
        count_ = count;
        rowHeight_ = rowHeight;
        UiScrollArea::layout(frame, {float(frame.w), float(count * rowHeight)});
    }

    int selected() const
    {
        return selected_;
    }
    int firstVisible() const
    {
        return int(offset().y) / rowHeight_;
    }
    int indexAt(SDL_FPoint point) const
    {
        if (!state().contains(point))
            return -1;
        return std::min(count_ - 1, int(point.y - state().viewport().y + offset().y) / rowHeight_);
    }

    void select(int index)
    {
        assert(index >= 0 && index < count_);
        selected_ = index;
        const float top = float(index * rowHeight_);
        const float bottom = top + rowHeight_;
        if (top < offset().y)
            scrollBy({0, top - offset().y});
        else if (bottom > offset().y + state().viewport().h)
            scrollBy({0, bottom - offset().y - state().viewport().h});
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.dx() || navigation.dy() || navigation.action == UiNavigation::Next ||
            navigation.action == UiNavigation::Previous)
        {
            select(std::clamp(selected_ + navigation.step(), 0, count_ - 1));
            return true;
        }
        return UiScrollArea::onNavigate(navigation);
    }

    PointerResult onPointerEvent(const PointerEvent &event) override
    {
        if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
        {
            pressed_ = indexAt(event.uiPosition);
        }
        const int pressed = pressed_;
        const auto result = UiScrollArea::onPointerEvent(event);
        if (result == PointerResult::Released)
        {
            if (pressed < 0 || pressed != indexAt(event.uiPosition))
                return PointerResult::Handled;
            select(pressed);
        }
        return result;
    }

    void onPointerInputReset() override
    {
        UiScrollArea::onPointerInputReset();
        pressed_ = -1;
    }

  private:
    int count_{};
    int rowHeight_ = 1;
    int selected_{};
    int pressed_ = -1;
};
