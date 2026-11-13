#pragma once

#include <SDL3/SDL_rect.h>

namespace UiGeometry
{
inline SDL_Rect inset(SDL_Rect frame, int padding)
{
    return { frame.x + padding, frame.y + padding, frame.w - padding * 2, frame.h - padding * 2 };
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
}    //namespace UiGeometry
