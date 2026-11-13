#pragma once
#include "Font.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include "Widget.h"

class TextBox : public Widget
{
public:
    TextBox() { }

    virtual ~TextBox() { }

    void setAlphaBox(Color outlineColor, Color backgroundColor);
    void setTexture(const std::string& path, int normal_id, int pass_id = -1, int press_id = -1);

    int getNormalTextureID() { return texture_normal_id_; }

    auto& setFontSize(this auto& self, int size)
    {
        static_cast<TextBox&>(self).setFontSizeImpl(size);
        return self;
    }

    auto& setText(this auto& self, std::string text)
    {
        static_cast<TextBox&>(self).setTextImpl(std::move(text));
        return self;
    }

    std::string getText() { return text_; }

    //注意：这个会导致焦点出现问题，通常是为了实现一些其他效果，请勿任意使用
    auto& setTextPosition(this auto& self, int x, int y)
    {
        auto& box = static_cast<TextBox&>(self);
        box.text_x_ = x;
        box.text_y_ = y;
        return self;
    }

    auto& setTextColor(this auto& self, Color normal, Color hover, Color pressed)
    {
        auto& box = static_cast<TextBox&>(self);
        box.color_normal_ = normal;
        box.color_pass_ = hover;
        box.color_press_ = pressed;
        return self;
    }

    auto& setTextColor(this auto& self, Color color)
    {
        static_cast<TextBox&>(self).color_normal_ = color;
        return self;
    }

    virtual void draw() override;

    auto& setHaveBox(this auto& self, bool haveBox)
    {
        static_cast<TextBox&>(self).have_box_ = haveBox;
        return self;
    }

  protected:

    std::string text_ = "";
    int font_size_ = 20;
    int text_x_ = 0, text_y_ = 0;
    Color color_normal_ = { 32, 32, 32, 255 };
    Color color_pass_ = { 255, 255, 255, 255 };
    Color color_press_ = { 255, 255, 255, 255 };
    bool have_box_ = true;
    bool have_alpha_box_ = false;
    Color outline_color_;
    Color background_color_;

    std::string texture_path_ = "";
    int texture_normal_id_ = -1, texture_pass_id_ = -1, texture_press_id_ = -1;    //三种状态的按钮图片

    bool resize_with_text_ = false;

private:
    void setFontSizeImpl(int size);
    void setTextImpl(std::string text);
};

class DismissibleTextBox : public UiScreen<int, TextBox>
{
public:
    DismissibleTextBox()
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        addChild<UiCanvasRegion>();
        onClick(*this, [this](const UiFlow&)
            {
                return complete(0);
            });
        auto dismissAction = [this](const UiFlow&)
        {
            return complete(-1);
        };
        onDismiss(dismissAction);
        onContextMenu(std::move(dismissAction));
    }
};
