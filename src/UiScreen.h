#pragma once

#include "Widget.h"

// 一般畫面由控制項處理裝置輸入；自訂底層控制項與場景才直接繼承 Widget。
class UiScreen : public Widget
{
  private:
    void onEvent(EngineEvent &) final {}
    PointerResult onPointerEvent(const PointerEvent &) final
    {
        return PointerResult::Ignored;
    }
    void onTouchSample(const TouchSample &) final {}
};
