#include "Button.h"
#include "ChessUiStyle.h"
#include "Font.h"
#include "TextureManager.h"
#include "UIRenderer.h"
#include <algorithm>

void Button::layout()
{
    if (!flat_style_ && (w_ == 0 || h_ == 0))
    {
        auto tex = TextureManager::getInstance()->getTexture(texture_path_, texture_normal_id_);
        if (tex)
        {
            w_ = tex->w;
            h_ = tex->h;
        }
    }
}

void Button::draw()
{
    using namespace KysChess::ChessUiStyle;
    auto state = getState();
    if (state == NodeNormal && hasKeyboardFocus())
    {
        state = NodePass;
    }
    if (flat_style_ || Engine::uiStyle() == 1)
    {
        auto frame = bounds();
        if (!flat_style_ && !text_.empty() && texture_path_.empty())
        {
            frame = Font::getBoxSize(Font::getTextDrawSize(text_), font_size_, x_ + text_x_, y_ + text_y_);
        }
        auto color = color_normal_;
        if (color.r < 64 && color.g < 64 && color.b < 64)
        {
            color = ink;
        }
        controlButton(frame, text_, font_size_,
                      { .hovered = enabled() && state != NodeNormal,
                        .focused = hasKeyboardFocus(),
                        .disabled = !enabled(),
                        .primary = flat_primary_ },
                      flat_icon_, color);
        return;
    }

    // 傳統貼圖外觀。
    int x = x_;
    int y = y_;
    auto id = texture_normal_id_;
    Color color = { 255, 255, 255, 255 };
    if (state == NodeNormal)
    {
        if (texture_normal_id_ == texture_pass_id_)
        {
            color = { 224, 224, 224, 255 };
        }
    }
    if (state == NodePass)
    {
        id = texture_pass_id_;
        x += 2;
    }
    else if (state == NodePress)
    {
        id = texture_press_id_;
        x += 2;
        y += 2;
    }
    UIRenderer::getInstance()->drawTexture(texture_path_, id, x, y, TextureManager::RenderInfo{ color, 192 });

    if (!text_.empty())
    {
        Color color_text = color_normal_;
        Font::getInstance()->drawWithBox(text_, font_size_, x + text_x_, y + text_y_, color_text, 255, 192);
    }
}
