#ifndef KYS_SRC_UI_SCROLL_STATE_H
#define KYS_SRC_UI_SCROLL_STATE_H

#include "UiTypes.h"
#include <algorithm>
#include <optional>

// Scroll state in logical canvas coordinates; content and rendering are owned by the host view.
class UiScrollState
{
public:
    enum class Axis
    {
        Horizontal,
        Vertical
    };

    struct Scrollbar
    {
        UiFloatRect track;
        UiFloatRect thumb;
    };

    void layout(UiRect viewport, UiSize content)
    {
        viewport_ = viewport;
        maximum_ = { std::max(0.0f, float(content.w - viewport.w)), std::max(0.0f, float(content.h - viewport.h)) };
        scrollBy({ });
    }

    bool contains(UiPoint point) const
    {
        return viewport_.contains(point);
    }

    void scrollBy(UiPoint delta)
    {
        offset_.x = std::clamp(offset_.x + delta.x, 0.0f, maximum_.x);
        offset_.y = std::clamp(offset_.y + delta.y, 0.0f, maximum_.y);
        // Preserves reading position when live content changes and re-anchors scrollbar dragging from the latest pointer position.
        if (scrollbarDrag_)
        {
            if (const auto bar = scrollbar(*scrollbarDrag_))
            {
                grabOffset_ = *scrollbarDrag_ == Axis::Vertical ? previous_.y - bar->thumb.y : previous_.x - bar->thumb.x;
            }
            else
            {
                cancelDrag();
            }
        }
    }

    void followBottom()
    {
        offset_.y = maximum_.y;
    }

    std::optional<Scrollbar> scrollbar(Axis axis) const
    {
        const bool vertical = axis == Axis::Vertical;
        const float extent = float(vertical ? viewport_.h : viewport_.w);
        const float maximum = vertical ? maximum_.y : maximum_.x;
        if (maximum == 0)
        {
            return { };
        }
        const float offset = vertical ? offset_.y : offset_.x;
        const float length = std::min(extent, std::max(32.0f, extent * extent / (extent + maximum)));
        const float start = (extent - length) * offset / maximum;
        const UiFloatRect track = vertical ? UiFloatRect{ float(viewport_.x + viewport_.w + 4), float(viewport_.y), 16, extent } : UiFloatRect{ float(viewport_.x), float(viewport_.y + viewport_.h + 4), extent, 16 };
        const UiFloatRect thumb = vertical ? UiFloatRect{ track.x, track.y + start, track.w, length } : UiFloatRect{ track.x + start, track.y, length, track.h };
        return Scrollbar{ track, thumb };
    }

    bool beginScrollbarDrag(UiPoint position)
    {
        for (const auto axis : { Axis::Vertical, Axis::Horizontal })
        {
            const auto bar = scrollbar(axis);
            if (!bar || !bar->track.contains(position))
            {
                continue;
            }
            scrollbarDrag_ = axis;
            dragging_ = false;
            previous_ = position;
            const bool vertical = axis == Axis::Vertical;
            const float coordinate = vertical ? position.y : position.x;
            const float start = vertical ? bar->thumb.y : bar->thumb.x;
            const float length = vertical ? bar->thumb.h : bar->thumb.w;
            grabOffset_ = bar->thumb.contains(position) ? coordinate - start : length / 2;
            drag(position);
            return true;
        }
        return false;
    }

    void beginDrag(UiPoint position)
    {
        scrollbarDrag_.reset();
        dragging_ = true;
        previous_ = position;
    }

    bool drag(UiPoint position)
    {
        if (scrollbarDrag_)
        {
            const auto bar = scrollbar(*scrollbarDrag_);
            if (!bar)
            {
                cancelDrag();
                return false;
            }
            const bool vertical = *scrollbarDrag_ == Axis::Vertical;
            const float travel = vertical ? bar->track.h - bar->thumb.h : bar->track.w - bar->thumb.w;
            const float start = vertical ? bar->track.y : bar->track.x;
            const float coordinate = vertical ? position.y : position.x;
            const float maximum = vertical ? maximum_.y : maximum_.x;
            const float offset = maximum * std::clamp((coordinate - start - grabOffset_) / travel, 0.0f, 1.0f);
            if (vertical)
            {
                offset_.y = offset;
            }
            else
            {
                offset_.x = offset;
            }
            previous_ = position;
            return true;
        }
        if (!dragging_)
        {
            return false;
        }
        scrollBy({ previous_.x - position.x, previous_.y - position.y });
        previous_ = position;
        return true;
    }

    void cancelDrag()
    {
        dragging_ = false;
        scrollbarDrag_.reset();
    }

    bool dragging() const
    {
        return dragging_ || scrollbarDrag_.has_value();
    }

    bool draggingScrollbar(Axis axis) const
    {
        return scrollbarDrag_ == axis;
    }

    UiPoint offset() const
    {
        return offset_;
    }

    UiPoint maximum() const
    {
        return maximum_;
    }

    UiRect viewport() const
    {
        return viewport_;
    }

private:
    UiRect viewport_{ };
    UiPoint maximum_{ };
    UiPoint offset_{ };
    UiPoint previous_{ };
    bool dragging_{ };
    std::optional<Axis> scrollbarDrag_;
    float grabOffset_{ };
};

#endif // KYS_SRC_UI_SCROLL_STATE_H
