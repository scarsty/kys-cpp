#pragma once
#include "Font.h"
#include "UiScreen.h"
#include "Widget.h"

class TextBox : public UiScreen<int>
{
public:
    UiBackground backgroundPolicy() const override
    {
        return UiBackground::PreviousScreen;
    }

    using Decision = int;

    static constexpr PointerActivationScope kPointerActivationScope = PointerActivationScope::HitTargetOnly;

    TextBox() { }

    virtual ~TextBox() { }

    void setAlphaBox(Color outlineColor, Color backgroundColor);
    void setTexture(const std::string& path, int normal_id, int pass_id = -1, int press_id = -1);

    int getNormalTextureID() { return texture_normal_id_; }

    void setFontSize(int size);
    void setText(std::string text);

    std::string getText() { return text_; }

    //注意：这个会导致焦点出现问题，通常是为了实现一些其他效果，请勿任意使用
    void setTextPosition(int x, int y)
    {
        text_x_ = x;
        text_y_ = y;
    }

    void setTextColor(Color c1, Color c2, Color c3);

    void setTextColor(Color c1) { color_normal_ = c1; }

    virtual void draw() override;

    UiTask<void> dismissAfterFrames(UiFlow ui, int frames);

    void setHaveBox(bool h) { have_box_ = h; }

    bool onConfirm() override
    {
        return completeFromInput(0);
    }

    bool onCancel() override
    {
        return completeFromInput(-1);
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
};

class DismissibleTextBox : public TextBox
{
public:
    static constexpr PointerActivationScope kPointerActivationScope = PointerActivationScope::Anywhere;

    PointerActivationScope pointerActivationScope() const override { return kPointerActivationScope; }
};
