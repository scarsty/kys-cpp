#include "Button.h"
#include "Font.h"
#include "TextureManager.h"

Button::Button(const std::string& path, int normal_id, int pass_id /*= -1*/, int press_id /*= -1*/) :
    Button()
{
    setTexture(path, normal_id, pass_id, press_id);
}

Button::~Button()
{
}

UiTask<void> Button::dealEvent(EngineEvent& e)
{
    result_ = -1;
    if (e.type == EVENT_MOUSE_BUTTON_UP)
    {
        if (inSide(e.motion.x, e.motion.y))
        {
            result_ = 0;
        }
    }
    return boost::cobalt::noop{};
}

void Button::draw()
{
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
        if (move_on_state_) { x += 2; }
    }
    else if (state_ == NodePress)
    {
        id = texture_press_id_;
        alpha = 255;
        if (move_on_state_)
        {
            x += 2;
            y += 2;
        }
    }
    if (alpha_ != 255) { alpha = alpha_; }
    TextureManager::getInstance()->renderTexture(texture_path_, id, x, y, { color, alpha });

    if (!text_.empty())
    {
        Color color_text = color_normal_;
        if (state_ == NodePass)
        {
            color_text = color_pass_;
        }
        else if (state_ == NodePress)
        {
            color_text = color_press_;
        }
        if (have_box_)
        {
            Font::getInstance()->drawWithBox(text_, font_size_, x + text_x_, y + text_y_, color_text, 255, alpha);
        }
        else
        {
            Font::getInstance()->draw(text_, font_size_, x + text_x_, y + text_y_, color_text, alpha);
        }
    }
}

ButtonGetKey::~ButtonGetKey()
{
}

UiTask<void> ButtonGetKey::dealEvent(EngineEvent& e)
{
    if (e.type == EVENT_KEY_UP)
    {
        result_ = e.key.key;
        setExit(true);
    }
    return boost::cobalt::noop{};
}
