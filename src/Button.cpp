#include "Button.h"
#include "Font.h"
#include "TextureManager.h"
#include "ChessUiStyle.h"
#include <algorithm>
#include <cmath>

Button::Button(const std::string& path, int normal_id, int pass_id /*= -1*/, int press_id /*= -1*/) :
    Button()
{
    setTexture(path, normal_id, pass_id, press_id);
}

Button::~Button()
{
}

bool Button::onEvent(EngineEvent& e)
{
    value_ = -1;
    return false;
}

Widget::PointerResult Button::onPointerEvent(const PointerEvent& event)
{
    return Widget::onPointerEvent(event);
}

void Button::draw()
{
    if (flat_style_)
    {
        using namespace KysChess::ChessUiStyle;
        controlSurface({x_, y_, w_, h_}, {.hovered = state_ != NodeNormal,
                                          .selected = visual_layers_.hasSelectionOverlay(),
                                          .focused = hasKeyboardFocus() || visual_layers_.hasCustomOutline(),
                                          .primary = flat_primary_});
        const int iconSize = font_size_ >= 28 ? 36 : 24;
        int size = font_size_;
        while (size > 12 && Font::getTextDrawSize(text_) * size / 2 > w_ - (flat_icon_ ? iconSize + 36 : 28)) --size;
        if (flat_icon_)
            asset("chess-preparation", iconId(*flat_icon_),
                {x_ + 14, y_ + (h_ - iconSize) / 2, iconSize, iconSize}, false, flat_primary_ ? darkLabel : gold);
        const Color textColor = flat_primary_ ? darkLabel
            : color_normal_.r < 64 && color_normal_.g < 64 && color_normal_.b < 64 ? ink : color_normal_;
        Font::getInstance()->draw(text_, size, x_ + (flat_icon_ ? std::max(text_x_, iconSize + 20) : text_x_),
            y_ + (h_ - size) / 2, textColor);
        return;
    }
    if (text_only_)
    {
        if (!text_.empty())
        {
            int x = x_ + text_x_;
            int y = y_ + text_y_;
            Color color = color_normal_;
            if (Engine::uiStyle() == 1 && color.r < 64 && color.g < 64 && color.b < 64)
            {
                color = { 240, 230, 210, 255 };
            }
            if (state_ == NodePass)
            {
                // Glow effect: draw a dimmer copy offset behind, then bright text
                Color glow = { color.r, color.g, color.b, 80 };
                Font::getInstance()->draw(text_, font_size_, x - 1, y - 1, glow, 80);
                Font::getInstance()->draw(text_, font_size_, x + 1, y + 1, glow, 80);
                color = { 255, 255, 255, 255 };
            }
            else if (state_ == NodePress)
            {
                x += 2;
                y += 2;
                color = { 255, 255, 200, 255 };
            }
            Font::getInstance()->draw(text_, font_size_, x, y, color, 255);
        }
        return;
    }

    //视情况重新计算尺寸
    if (w_ * h_ == 0)
    {
        auto tex = TextureManager::getInstance()->getTexture(texture_path_, texture_normal_id_);
        if (tex)
        {
            w_ = tex->w;
            h_ = tex->h;
        }
    }

    if (Engine::uiStyle() == 1)
    {
        // Dark translucent style for buttons
        int x = x_;
        int y = y_;
        int radius = 8;
        Color bg, outline;
        if (state_ == NodePass)
        {
            bg = { 30, 30, 30, 200 };
            outline = { 220, 200, 150, 240 };
            x += 1;
        }
        else if (state_ == NodePress)
        {
            bg = { 60, 55, 40, 220 };
            outline = { 255, 230, 160, 255 };
            x += 2;
            y += 2;
        }
        else
        {
            bg = { 0, 0, 0, 180 };
            outline = { 180, 170, 140, 200 };
        }

        const auto& customOutline = visual_layers_.customOutline();
        const auto& selectionOverlay = visual_layers_.selectionOverlay();

        // Apply custom outline color if set
        if (customOutline)
        {
            outline = *customOutline;
        }

        uint8_t alpha = alpha_;
        bg.a = (uint8_t)(bg.a * alpha / 255);
        outline.a = (uint8_t)(outline.a * alpha / 255);

        // Determine the box area: use text-based sizing for text buttons, texture sizing otherwise
        int bx = x, by = y, bw = w_, bh = h_;
        if (!text_.empty() && texture_path_.empty())
        {
            auto r = Font::getBoxSize(Font::getTextDrawSize(text_), font_size_, x + text_x_, y + text_y_);
            bx = r.x;
            by = r.y;
            bw = r.w;
            bh = r.h;
        }
        Engine::getInstance()->fillRoundedRect(bg, bx, by, bw, bh, radius);
        // Only draw outline if custom outline is set, animating, or in interactive state
        if (animate_outline_)
        {
            // Draw a subtle fill tint using the outline color for immediate visibility
            Color tint = outline;
            tint.a = (uint8_t)(std::min(255, (int)outline.a) * 25 / 255);  // ~10% alpha tint
            Engine::getInstance()->fillRoundedRect(tint, bx, by, bw, bh, radius);

            // Draw a constant static outline underneath for persistent visibility
            Color staticOutline = outline;
            staticOutline.a = (uint8_t)(std::min(255, (int)outline.a) * 100 / 255);  // ~40% alpha
            for (int t = 0; t < outline_thickness_; t++)
            {
                int off = t;
                int r = std::max(0, radius - t);
                Engine::getInstance()->drawRoundedRect(staticOutline,
                    bx - off, by - off, bw + 2 * off, bh + 2 * off, r + off);
            }

            // Draw animated marching dots on top
            double phase = std::fmod(Engine::getTicks() * 0.0005, 1.0);  // one revolution per ~2 seconds
            for (int t = 0; t < outline_thickness_; t++)
            {
                int off = t;
                int r = std::max(0, radius - t);
                Engine::getInstance()->drawAnimatedRoundedRect(outline,
                    bx - off, by - off, bw + 2 * off, bh + 2 * off, r + off, phase);
            }
        }
        else if (customOutline || state_ != NodeNormal)
        {
            Engine::getInstance()->drawRoundedRect(outline, bx, by, bw, bh, radius);
        }

        if (selectionOverlay)
        {
            Color fill = selectionOverlay->fill;
            fill.a = (uint8_t)(fill.a * alpha / 255);
            if (fill.a > 0)
            {
                Engine::getInstance()->fillRoundedRect(fill, bx, by, bw, bh, radius);
            }

            Color selectionOutline = selectionOverlay->outline;
            selectionOutline.a = (uint8_t)(selectionOutline.a * alpha / 255);
            const int baseOffset = (customOutline || animate_outline_ || state_ != NodeNormal) ? std::max(1, outline_thickness_) : 0;
            for (int t = 0; t < selectionOverlay->thickness; t++)
            {
                int off = baseOffset + t;
                int r = std::max(0, radius - off);
                Engine::getInstance()->drawRoundedRect(selectionOutline,
                    bx - off, by - off, bw + 2 * off, bh + 2 * off, r + off);
            }
        }

        if (!text_.empty())
        {
            Color color_text = color_normal_;
            if (color_text.r < 64 && color_text.g < 64 && color_text.b < 64)
            {
                color_text = { 240, 230, 210, 255 };
            }
            if (state_ == NodePass && !visual_layers_.keepsTextColorDuringSelection())
            {
                color_text = { 255, 255, 255, 255 };
            }
            else if (state_ == NodePress)
            {
                color_text = { 255, 255, 200, 255 };
            }
            Font::getInstance()->draw(text_, font_size_, x + text_x_, y + text_y_, color_text, 255);
        }
        return;
    }

    // Classic texture style
    int x = x_;
    int y = y_;
    auto id = texture_normal_id_;
    Color color = { 255, 255, 255, 255 };
    uint8_t alpha = 255;
    if (state_ == NodeNormal)
    {
        if (texture_normal_id_ == texture_pass_id_)
        {
            color = { 224, 224, 224, 255 };
        }
    }
    if (state_ == NodePass)
    {
        id = texture_pass_id_;
        alpha = 240;
        x += 2;
    }
    else if (state_ == NodePress)
    {
        id = texture_press_id_;
        alpha = 255;
        x += 2;
        y += 2;
    }
    if (alpha_ != 255) { alpha = alpha_; }
    TextureManager::getInstance()->renderTexture(texture_path_, id, x, y, TextureManager::RenderInfo{ color, alpha });

    if (!text_.empty())
    {
        Color color_text = color_normal_;
        Font::getInstance()->drawWithBox(text_, font_size_, x + text_x_, y + text_y_, color_text, 255, alpha);
    }
}

ButtonGetKey::~ButtonGetKey()
{
}

bool ButtonGetKey::onEvent(EngineEvent& e)
{
    if (e.type == EVENT_KEY_UP)
    {
        return completeFromInput(e.key.key);
    }
    return false;
}
