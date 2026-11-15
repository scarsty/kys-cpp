#include "Button.h"
#include "Font.h"

void Button::draw()
{
    using namespace KysChess::ChessUiStyle;
    auto frame = bounds();
    if (resize_with_text_ && !text_.empty())
    {
        frame = Font::getBoxSize(Font::getTextDrawSize(text_), font_size_, x_, y_);
    }
    controlButton(frame, text_, font_size_,
        { .hovered = enabled() && getState() != NodeNormal,
            .pressed = enabled() && getState() == NodePress,
            .focused = hasKeyboardFocus(),
            .disabled = !enabled(),
            .primary = flat_primary_ },
        flat_icon_, color_normal_);
}
