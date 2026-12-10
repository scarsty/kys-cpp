#ifndef KYS_SRC_UI_REGION_H
#define KYS_SRC_UI_REGION_H

#include "ChessUiStyle.h"
#include "Widget.h"

// Invisible interactive hit target allowing custom-drawn screens to reuse standard widget hit-testing and interaction bounds.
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

// Placed behind other widgets so empty screen areas share the same pointer capture and click-commit path.
class UiCanvasRegion : public UiRegion
{
public:
    void layout() override
    {
        auto* engine = Engine::getInstance();
        setFrame({ 0, 0, engine->getUIWidth(), engine->getUIHeight() });
    }
};

#endif // KYS_SRC_UI_REGION_H
