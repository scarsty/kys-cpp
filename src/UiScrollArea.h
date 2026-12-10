#ifndef KYS_SRC_UI_SCROLL_AREA_H
#define KYS_SRC_UI_SCROLL_AREA_H

#include "UiScrollBar.h"
#include "UiScrollState.h"
#include "Widget.h"
#include <cmath>

// Scrollable widget usable with custom-drawn content; owns capture, dragging, and keyboard scrolling.
class UiScrollArea : public Widget
{
public:
    enum class Keys
    {
        All,
        Vertical,
        Pages
    };

    explicit UiScrollArea(Keys keys = Keys::All) : keys_(keys)
    {
        setPointerBehavior(PointerBehavior::Gesture);
    }

    void layout(UiRect viewport, UiSize content)
    {
        scroll_.layout(viewport, content);
        setPosition(viewport.x, viewport.y).setSize(viewport.w + 20, viewport.h + 20);
        if (following_)
        {
            scroll_.followBottom();
        }
    }

    const UiScrollState& state() const
    {
        return scroll_;
    }

    void drawScrollbars() const
    {
        drawUiScrollbars(scroll_);
    }

    UiPoint offset() const
    {
        return scroll_.offset();
    }

    UiPoint maximum() const
    {
        return scroll_.maximum();
    }

    void scrollBy(UiPoint delta)
    {
        scroll_.scrollBy(delta);
    }

    bool followingLatest() const
    {
        return following_;
    }

    void setFollowLatest(bool follow)
    {
        following_ = follow;
        if (follow)
        {
            scroll_.followBottom();
        }
    }

    // Screen scroll shortcuts invoke this command directly without redispatching child input.
    bool scroll(UiNavigation navigation)
    {
        if ((keys_ != Keys::All && navigation.dx()) || (keys_ == Keys::Pages && navigation.dy()))
        {
            return false;
        }
        UiPoint delta{ };
        switch (navigation.action)
        {
        case UiNavigation::Up:
            delta.y = -30;
            break;
        case UiNavigation::Down:
            delta.y = 30;
            break;
        case UiNavigation::Left:
            delta.x = -30;
            break;
        case UiNavigation::Right:
            delta.x = 30;
            break;
        case UiNavigation::PageUp:
            delta.y = -float(scroll_.viewport().h - 30);
            break;
        case UiNavigation::PageDown:
            delta.y = float(scroll_.viewport().h - 30);
            break;
        case UiNavigation::First:
            delta.y = -scroll_.offset().y;
            break;
        case UiNavigation::Last:
            delta.y = scroll_.maximum().y - scroll_.offset().y;
            break;
        default:
            return false;
        }
        userScroll(delta);
        return true;
    }

    PointerResult onPointerEvent(const PointerEvent& event) final
    {
        if (event.phase == PointerPhase::Cancel)
        {
            cancelDrag();
            return PointerResult::Handled;
        }
        if (event.phase == PointerPhase::Wheel)
        {
            const auto before = offset();
            userScroll({ -event.wheel.x * 36, -event.wheel.y * 36 });
            return before.x != offset().x || before.y != offset().y ? PointerResult::Handled : PointerResult::Ignored;
        }
        if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
        {
            focus();
            start_ = event.uiPosition;
            contentStart_ = contentPoint(event.uiPosition);
            dragged_ = scroll_.beginScrollbarDrag(event.uiPosition);
            if (dragged_)
            {
                following_ = false;
            }
            else
            {
                scroll_.beginDrag(event.uiPosition);
            }
            return PointerResult::Captured;
        }
        if (event.phase == PointerPhase::Motion && scroll_.dragging())
        {
            if (std::hypot(event.uiPosition.x - start_.x, event.uiPosition.y - start_.y) >= 8)
            {
                dragged_ = true;
            }
            if (dragged_ && scroll_.drag(event.uiPosition))
            {
                following_ = false;
            }
            return PointerResult::Handled;
        }
        if (event.phase == PointerPhase::ButtonUp && event.button == SDL_BUTTON_LEFT)
        {
            const bool tap = !dragged_ && scroll_.contains(start_) && scroll_.contains(event.uiPosition);
            cancelDrag();
            return tap && onTap(contentStart_, contentPoint(event.uiPosition), event) ? PointerResult::Clicked : PointerResult::Handled;
        }
        return PointerResult::Ignored;
    }

protected:
    bool onNavigate(UiNavigation navigation) override { return scroll(navigation); }

    // Receives content coordinates at press and release separately so intermediate scrolling does not misidentify a row.
    virtual bool onTap(UiPoint, UiPoint, const PointerEvent&) { return true; }

    UiPoint contentPoint(UiPoint point) const
    {
        const auto viewport = scroll_.viewport();
        return { point.x - viewport.x + offset().x, point.y - viewport.y + offset().y };
    }

private:
    void cancelDrag()
    {
        scroll_.cancelDrag();
        dragged_ = false;
    }

    UiScrollState scroll_;
    Keys keys_;
    UiPoint start_{ };
    UiPoint contentStart_{ };
    bool dragged_{ };
    bool following_{ };

    void userScroll(UiPoint delta)
    {
        following_ = false;
        scroll_.scrollBy(delta);
    }
};

#endif // KYS_SRC_UI_SCROLL_AREA_H
