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

    auto& setAlpha(this auto& self, uint8_t alpha)
    {
        static_cast<Button&>(self).alpha_ = alpha;
        return self;
    }

    auto& setTextOnly(this auto& self, bool textOnly)
    {
        static_cast<Button&>(self).text_only_ = textOnly;
        return self;
    }

    auto& setFlatStyle(this auto& self, int width, int height)
    {
        auto& button = static_cast<Button&>(self);
        button.flat_style_ = true;
        button.text_only_ = false;
        button.resize_with_text_ = false;
        button.setSize(width, height).setTextPosition(14, (height - button.font_size_) / 2);
        return self;
    }

    auto& setFlatPrimary(this auto& self, bool value)
    {
        static_cast<Button&>(self).flat_primary_ = value;
        return self;
    }

    auto& setFlatIcon(this auto& self, KysChess::ChessUiStyle::Icon icon)
    {
        auto& button = static_cast<Button&>(self);
        button.flat_icon_ = icon;
        button.setTextPosition(48, button.text_y_);
        return self;
    }

};
