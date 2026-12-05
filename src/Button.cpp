#include "Button.h"
#include "Font.h"

void Button::draw()
{
    using namespace KysChess::ChessUiStyle;
    const bool focused = hasKeyboardFocus();
    const bool hovered = enabled() && (getState() != NodeNormal || focused);
    if (resize_with_text_ && !text_.empty())
    {
        // Text menu items keep a distinct hover border; fixed-size chess buttons use the flat style.
        const bool pressed = enabled() && getState() == NodePress;
        const int x = x_ + (pressed ? 2 : hovered ? 1 : 0);
        const int y = y_ + (pressed ? 2 : 0);
        const auto frame = Font::getBoxSize(Font::getTextDrawSize(text_), font_size_, x, y);
        auto fill = pressed ? Color{ 60, 55, 40, 220 } : hovered ? Color{ 30, 30, 30, 200 } : Color{ 0, 0, 0, 180 };
        auto border = pressed ? Color{ 255, 230, 160, 255 } : Color{ 220, 200, 150, 240 };
        fill.a = static_cast<uint8_t>(fill.a * 192 / 255);
        border.a = static_cast<uint8_t>(border.a * 192 / 255);
        auto* renderer = UIRenderer::getInstance();
        renderer->fillRoundedRect(enabled() ? fill : disabledFill, frame.x, frame.y, frame.w, frame.h, 8);
        if (hovered)
        {
            renderer->drawRoundedRect(border, frame.x, frame.y, frame.w, frame.h, 8);
        }
        const auto color = !enabled() ? muted : pressed ? Color{ 255, 255, 200, 255 }
            : hovered ? Color{ 255, 255, 255, 255 } : color_normal_;
        Font::getInstance()->draw(text_, font_size_, x, y, color);
        return;
    }
    controlButton(bounds(), text_, font_size_,
        { .hovered = hovered,
            .focused = focused,
            .disabled = !enabled(),
            .primary = flat_primary_ },
        flat_icon_, color_normal_);
}
