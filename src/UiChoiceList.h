#ifndef KYS_SRC_UI_CHOICE_LIST_H
#define KYS_SRC_UI_CHOICE_LIST_H

#include "UiFocus.h"
#include "UiScrollArea.h"

// Scrolling and selection for fixed-height items; ending a drag does not also commit an item.
class UiChoiceList : public UiScrollArea
{
  public:
      void layoutChoices(UiRect frame, int count, int rowHeight)
      {
          count_ = count;
          rowHeight_ = rowHeight;
          UiScrollArea::layout(frame, { frame.w, count * rowHeight });
      }

    int selected() const
    {
        return selected_;
    }

    int choiceCount() const
    {
        return count_;
    }
    int firstVisible() const
    {
        return int(offset().y) / rowHeight_;
    }

    int indexAt(UiPoint point) const
    {
        if (!state().contains(point))
            return -1;
        return std::min(count_ - 1, int(contentPoint(point).y) / rowHeight_);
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

protected:
    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.dx() || navigation.dy() || navigation.action == UiNavigation::Next ||
            navigation.action == UiNavigation::Previous)
        {
            select(std::clamp(selected_ + navigation.step(), 0, count_ - 1));
            return true;
        }
        return scroll(navigation);
    }

    bool onTap(UiPoint start, UiPoint end, const PointerEvent&) override
    {
        const int pressed = int(start.y) / rowHeight_;
        if (pressed < 0 || pressed >= count_ || pressed != int(end.y) / rowHeight_)
        {
            return false;
        }
        select(pressed);
        return true;
    }

  private:
    int count_{};
    int rowHeight_ = 1;
    int selected_{};
};

#endif // KYS_SRC_UI_CHOICE_LIST_H
