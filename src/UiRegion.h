#pragma once

#include "ChessUiStyle.h"
#include "Widget.h"

// 不繪製外觀的互動目標；自繪畫面沿用一般控制項的命中與操作範圍。
class UiRegion : public Widget
{
  public:
    void setFrame(SDL_Rect frame)
    {
        setPosition(frame.x, frame.y);
        setSize(frame.w, frame.h);
    }

    KysChess::ChessUiStyle::ControlState interaction() const
    {
        const auto point = PointerInput::instance().logicalPointerUiPosition();
        return {
            .hovered = enabled() && inSideUi(point.x, point.y), .focused = hasKeyboardFocus(), .disabled = !enabled()};
    }

    PointerResult onPointerEvent(const PointerEvent &event) override
    {
        const auto result = Widget::onPointerEvent(event);
        if (event.phase == PointerPhase::ButtonUp)
            state_ = inSideUi(event.uiPosition.x, event.uiPosition.y) ? NodePass : NodeNormal;
        return result;
    }

    void onPointerInputReset() override
    {
        state_ = NodeNormal;
    }
};
