#pragma once
#include "ChessUiStyle.h"
#include "TextBox.h"
#include <optional>

class Button : public TextBox
{
    uint8_t alpha_ = 192;
    bool text_only_ = false;
    bool flat_style_ = false;
    bool flat_primary_{ };
    std::optional<KysChess::ChessUiStyle::Icon> flat_icon_;

public:
    Button() { resize_with_text_ = true; }

    Button(const std::string& path, int normal_id, int pass_id = -1, int press_id = -1);

    void draw() override;

    void setAlpha(uint8_t alpha) { alpha_ = alpha; }

    void setTextOnly(bool t) { text_only_ = t; }

    void setFlatStyle(int width, int height)
    {
        flat_style_ = true;
        text_only_ = false;
        resize_with_text_ = false;
        setSize(width, height);
        setTextPosition(14, (height - font_size_) / 2);
    }

    void setFlatPrimary(bool value) { flat_primary_ = value; }


    void setFlatIcon(KysChess::ChessUiStyle::Icon icon)
    {
        flat_icon_ = icon;
        setTextPosition(48, text_y_);
    }

};
