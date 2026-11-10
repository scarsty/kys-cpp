#pragma once

#include "PointerInput.h"
#include <algorithm>
#include <optional>

// 邏輯畫布座標的捲動狀態；內容與繪製由原生檢視持有。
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
        SDL_FRect track;
        SDL_FRect thumb;
    };

    void layout(SDL_Rect viewport, SDL_FPoint content)
    {
        viewport_ = viewport;
        maximum_ = { std::max(0.0f, content.x - viewport.w), std::max(0.0f, content.y - viewport.h) };
        scrollBy({ });
    }

    bool contains(SDL_FPoint point) const
    {
        return point.x >= viewport_.x && point.x < viewport_.x + viewport_.w
            && point.y >= viewport_.y && point.y < viewport_.y + viewport_.h;
    }

    void scrollBy(SDL_FPoint delta)
    {
        offset_.x = std::clamp(offset_.x + delta.x, 0.0f, maximum_.x);
        offset_.y = std::clamp(offset_.y + delta.y, 0.0f, maximum_.y);
        // 即時內容改變時保留閱讀位置，並以最後的指標位置重新建立拖曳基準。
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
        const SDL_FRect track = vertical ? SDL_FRect{ float(viewport_.x + viewport_.w + 4), float(viewport_.y), 16, extent } : SDL_FRect{ float(viewport_.x), float(viewport_.y + viewport_.h + 4), extent, 16 };
        const SDL_FRect thumb = vertical ? SDL_FRect{ track.x, track.y + start, track.w, length } : SDL_FRect{ track.x + start, track.y, length, track.h };
        return Scrollbar{ track, thumb };
    }

    bool beginScrollbarDrag(SDL_FPoint position)
    {
        for (const auto axis : { Axis::Vertical, Axis::Horizontal })
        {
            const auto bar = scrollbar(axis);
            if (!bar || !SDL_PointInRectFloat(&position, &bar->track))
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
            grabOffset_ = SDL_PointInRectFloat(&position, &bar->thumb) ? coordinate - start : length / 2;
            drag(position);
            return true;
        }
        return false;
    }

    void beginDrag(SDL_FPoint position)
    {
        scrollbarDrag_.reset();
        dragging_ = true;
        previous_ = position;
    }

    bool drag(SDL_FPoint position)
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

    SDL_FPoint offset() const
    {
        return offset_;
    }

    SDL_FPoint maximum() const
    {
        return maximum_;
    }

    SDL_Rect viewport() const
    {
        return viewport_;
    }

private:
    SDL_Rect viewport_{ };
    SDL_FPoint maximum_{ };
    SDL_FPoint offset_{ };
    SDL_FPoint previous_{ };
    bool dragging_{ };
    std::optional<Axis> scrollbarDrag_;
    float grabOffset_{ };
};
