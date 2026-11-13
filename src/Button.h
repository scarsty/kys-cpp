#pragma once
#include "ChessUiStyle.h"
#include "TextBox.h"
#include <optional>

class Button : public TextBox
{
    bool flat_style_ = false;
    bool flat_primary_{ };
    std::optional<KysChess::ChessUiStyle::Icon> flat_icon_;

public:
    Button() { resize_with_text_ = true; }

    void draw() override;

    auto& setFlatStyle(this auto& self, int width, int height)
    {
        auto& button = static_cast<Button&>(self);
        button.flat_style_ = true;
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
