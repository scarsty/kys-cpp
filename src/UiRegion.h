#pragma once

#include "ChessUiStyle.h"
#include "Widget.h"

// 不繪製外觀的互動目標；自繪畫面沿用一般控制項的命中與操作範圍。
class UiRegion : public Widget
{
public:
    auto& setFrame(this auto& self, UiRect frame)
    {
        static_cast<UiRegion&>(self).setPosition(frame.x, frame.y).setSize(frame.w, frame.h);
        return self;
    }

    explicit UiRegion(UiRect frame = { })
    {
        setPointerBehavior(PointerBehavior::Click);
        setFrame(frame);
    }

    void setPointerClick(bool enabled)
    {
        setPointerBehavior(enabled ? PointerBehavior::Click : PointerBehavior::Passive);
    }

    KysChess::ChessUiStyle::ControlState interaction() const
    {
        const auto point = PointerInput::instance().logicalPointerUiPosition();
        return {
            .hovered = enabled() && inSideUi(point), .focused = hasKeyboardFocus(), .disabled = !enabled()
        };
    }
};

// 放在其他控制項後方，讓畫面空白處使用相同的點擊擷取與確認路徑。
class UiCanvasRegion : public UiRegion
{
public:
    void layout() override
    {
        auto* engine = Engine::getInstance();
        setFrame({ 0, 0, engine->getUIWidth(), engine->getUIHeight() });
    }
};
