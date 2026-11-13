#pragma once

#include <SDL3/SDL_rect.h>

namespace UiGeometry
{
inline SDL_Rect inset(SDL_Rect frame, int horizontal, int vertical)
{
    return { frame.x + horizontal, frame.y + vertical, frame.w - horizontal * 2, frame.h - vertical * 2 };
}

inline SDL_Rect inset(SDL_Rect frame, int padding)
{
    return inset(frame, padding, padding);
}

// 切出一段並扣除間距；呼叫端只為實際存在的區段保留空間。
inline SDL_Rect takeTop(SDL_Rect& remaining, int height, int gap = 0)
{
    const SDL_Rect section{ remaining.x, remaining.y, remaining.w, height };
    remaining.y += height + gap;
    remaining.h -= height + gap;
    return section;
}

inline SDL_Rect takeBottom(SDL_Rect& remaining, int height, int gap = 0)
{
    const SDL_Rect section{ remaining.x, remaining.y + remaining.h - height, remaining.w, height };
    remaining.h -= height + gap;
    return section;
}

inline SDL_Rect takeRight(SDL_Rect& remaining, int width, int gap = 0)
{
    const SDL_Rect section{ remaining.x + remaining.w - width, remaining.y, width, remaining.h };
    remaining.w -= width + gap;
    return section;
}

// 固定行列的等寬等高格子；最後一列可以只填部分項目。
inline SDL_Rect gridCell(SDL_Rect frame, int index, int columns, int rows, SDL_Point gap = { })
{
    const int width = (frame.w - (columns - 1) * gap.x) / columns;
    const int height = (frame.h - (rows - 1) * gap.y) / rows;
    return { frame.x + index % columns * (width + gap.x), frame.y + index / columns * (height + gap.y), width, height };
}
}    //namespace UiGeometry
