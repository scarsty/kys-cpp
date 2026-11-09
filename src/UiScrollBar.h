#pragma once

#include "UiScrollState.h"
#include "ChessUiStyle.h"

inline void drawUiScrollbars(const UiScrollState& scroll)
{
    using namespace KysChess::ChessUiStyle;
    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    for (const auto axis : { UiScrollState::Axis::Vertical, UiScrollState::Axis::Horizontal })
    {
        const auto bar = scroll.scrollbar(axis);
        if (!bar)
        {
            continue;
        }
        const auto& track = bar->track;
        const auto& thumb = bar->thumb;
        const bool hovered = SDL_PointInRectFloat(&pointer, &track);
        panel(int(track.x), int(track.y), int(track.w), int(track.h), quietFill);
        panel(int(thumb.x), int(thumb.y), int(thumb.w), int(thumb.h),
              scroll.draggingScrollbar(axis) ? gold : hovered ? context :
                                                                muted);
    }
}
