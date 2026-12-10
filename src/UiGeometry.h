#ifndef KYS_SRC_UI_GEOMETRY_H
#define KYS_SRC_UI_GEOMETRY_H

#include "UiTypes.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <optional>

namespace UiGeometry
{
inline UiRect inset(UiRect frame, int horizontal, int vertical)
{
    return { frame.x + horizontal, frame.y + vertical, frame.w - horizontal * 2, frame.h - vertical * 2 };
}

inline UiRect inset(UiRect frame, int padding)
{
    return inset(frame, padding, padding);
}

// Slices a strip and subtracts the gap; callers reserve space only for sections that are actually present.
inline UiRect takeTop(UiRect& remaining, int height, int gap = 0)
{
    const UiRect section{ remaining.x, remaining.y, remaining.w, height };
    remaining.y += height + gap;
    remaining.h -= height + gap;
    return section;
}

inline UiRect takeBottom(UiRect& remaining, int height, int gap = 0)
{
    const UiRect section{ remaining.x, remaining.y + remaining.h - height, remaining.w, height };
    remaining.h -= height + gap;
    return section;
}

inline UiRect takeRight(UiRect& remaining, int width, int gap = 0)
{
    const UiRect section{ remaining.x + remaining.w - width, remaining.y, width, remaining.h };
    remaining.w -= width + gap;
    return section;
}

// Uniform-size cells in a fixed grid; the final row may be partially filled.
inline UiRect gridCell(UiRect frame, int index, int columns, int rows, UiSize gap = { })
{
    const int width = (frame.w - (columns - 1) * gap.w) / columns;
    const int height = (frame.h - (rows - 1) * gap.h) / rows;
    return { frame.x + index % columns * (width + gap.w), frame.y + index / columns * (height + gap.h), width, height };
}

inline std::optional<UiRect> intersection(UiRect a, UiRect b)
{
    const int x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    const int right = std::min(a.x + a.w, b.x + b.w), bottom = std::min(a.y + a.h, b.y + b.h);
    if (right <= x || bottom <= y)
    {
        return std::nullopt;
    }
    return UiRect{ x, y, right - x, bottom - y };
}

// Shared column bounds for headers and rows; callers control icons, alignment, and padding inside each column.
template <std::size_t N>
struct TableColumns
{
    std::array<int, N> boundaries;

    constexpr int width(std::size_t column) const
    {
        assert(column + 1 < N);
        return boundaries[column + 1] - boundaries[column];
    }

    constexpr UiRect cell(UiRect row, std::size_t column) const
    {
        const int cellWidth = width(column);
        return { row.x + boundaries[column], row.y, cellWidth, row.h };
    }
};

enum class Side
{
    Above,
    Below,
    Left,
    Right
};
enum class Alignment
{
    Start,
    Center
};

// Prefers the requested side; flips to the opposite side if it does not fit, then clamps to the available area.
inline UiRect placeNear(UiRect anchor, UiSize size, UiRect area, Side side = Side::Above,
    Alignment alignment = Alignment::Start, int gap = 8)
{
    const bool vertical = side == Side::Above || side == Side::Below;
    const bool before = side == Side::Above || side == Side::Left;
    const int start = vertical ? anchor.y : anchor.x;
    const int extent = vertical ? anchor.h : anchor.w;
    const int length = vertical ? size.h : size.w;
    const int minimum = vertical ? area.y : area.x;
    const int maximum = minimum + (vertical ? area.h : area.w);
    int primary = before ? start - gap - length : start + extent + gap;
    if (primary < minimum || primary + length > maximum)
    {
        const int opposite = before ? start + extent + gap : start - gap - length;
        if (opposite >= minimum && opposite + length <= maximum)
        {
            primary = opposite;
        }
    }
    const int cross = vertical ? anchor.x : anchor.y;
    int offset{ };
    if (alignment == Alignment::Center)
    {
        const int crossExtent = vertical ? anchor.w : anchor.h;
        const int crossLength = vertical ? size.w : size.h;
        offset = (crossExtent - crossLength) / 2;
    }
    UiRect frame{ vertical ? cross + offset : primary, vertical ? primary : cross + offset, size.w, size.h };
    frame.x = std::clamp(frame.x, area.x, std::max(area.x, area.x + area.w - frame.w));
    frame.y = std::clamp(frame.y, area.y, std::max(area.y, area.y + area.h - frame.h));
    return frame;
}
}    //namespace UiGeometry

#endif // KYS_SRC_UI_GEOMETRY_H
