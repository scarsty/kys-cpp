#pragma once
#include "UiFlow.h"

#include "TextBox.h"
#include <string>

class TextInput : public TextBox
{
public:
    TextInput() = default;
    TextInput(const std::string& title, int font_size);

    void setTitle(const std::string& t) { title_ = t; }

    bool onEvent(EngineEvent& e) override;

    std::optional<SDL_Rect> textInputArea() const override
    {
        return SDL_Rect{ text_x_, text_y_, font_size_ * 15, font_size_ };
    }

    virtual void draw() override;

    void setText(const std::string& text) { text_ = text; }

    std::string getText() { return text_; }

    virtual void setInputPosition(int x, int y);

    void setTextColor(Color c) { color_ = c; }

protected:
    std::string title_;
    int text_x_ = 0, text_y_ = 0;
    Color color_ = { 32, 32, 32, 255 };
};

class InputBox : public UiScreen<int, TextInput>
{
public:
    using UiScreen<int, TextInput>::UiScreen;

    UiTask<int> run(UiFlow& ui) { return ui.choose(*this); }

    bool onConfirm() override { return completeFromInput(0); }

    bool onCancel() override { return completeFromInput(-1); }
};
