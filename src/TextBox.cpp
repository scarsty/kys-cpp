#include "TextBox.h"
#include "Font.h"
#include "TextureManager.h"
#include "UIRenderer.h"

void TextBox::setFontSizeImpl(int size)
{
    for (const auto& c : getChilds())
    {
        auto t = dynamic_cast<TextBox*>(c.get());
        if (t)
        {
            t->setFontSize(size);
        }
    }
    font_size_ = size;
    if (resize_with_text_)
    {
        w_ = font_size_ * Font::getTextDrawSize(text_) / 2;
        h_ = font_size_;
    }
}

void TextBox::setTextImpl(std::string text)
{
    text_ = text;
    if (resize_with_text_ && texture_normal_id_ < 0)
    {
        w_ = font_size_ * Font::getTextDrawSize(text_) / 2;
        h_ = font_size_;
    }
}

void TextBox::setTexture(const std::string& path, int normal_id, int pass_id /*= -1*/, int press_id /*= -1*/)
{
    if (pass_id < 0) { pass_id = normal_id; }
    if (press_id < 0) { press_id = normal_id; }
    texture_path_ = path;
    texture_normal_id_ = normal_id;
    texture_pass_id_ = pass_id;
    texture_press_id_ = press_id;
}

void TextBox::draw()
{
    if (!texture_path_.empty())
    {
        if (Engine::uiStyle() == 1)
        {
            // Replace texture background with dark translucent rounded box
            int radius = 8;
            Color bg = { 0, 0, 0, 180 };
            Color outline = { 180, 170, 140, 200 };
            UIRenderer::getInstance()->fillRoundedRect(bg, x_, y_, w_, h_, radius);
            UIRenderer::getInstance()->drawRoundedRect(outline, x_, y_, w_, h_, radius);
        }
        else
        {
            UIRenderer::getInstance()->drawTexture(texture_path_, texture_normal_id_, x_, y_, TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 255 });
        }
    }
    //实际上仅用了一个颜色，需要有颜色变化请用button
    if (!text_.empty())
    {
        Color draw_color = color_normal_;
        if (Engine::uiStyle() == 1 && draw_color.r < 64 && draw_color.g < 64 && draw_color.b < 64)
        {
            draw_color = { 240, 230, 210, 255 };
        }
        // 深色樣式已有貼圖背景時，不再替文字疊加方框。
        bool skip_box = Engine::uiStyle() == 1 && !texture_path_.empty();
        if (have_box_ && !skip_box)
        {
            Font::getInstance()->drawWithBox(text_, font_size_, x_ + text_x_, y_ + text_y_, draw_color, 255);
        }
        else
        {
            Font::getInstance()->draw(text_, font_size_, x_ + text_x_, y_ + text_y_, draw_color, 255);
        }
    }
}
