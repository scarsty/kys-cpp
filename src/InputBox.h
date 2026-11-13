#pragma once
#include "UiScreen.h"

#include "TextBox.h"
#include "TextInputState.h"
#include <string>

class TextInput : public TextBox
{
public:
    TextInput() = default;
    TextInput(const std::string& title, int font_size);

    auto& setTitle(this auto& self, const std::string& title)
    {
        static_cast<TextInput&>(self).title_ = title;
        return self;
    }

    bool onEvent(EngineEvent& e) override;

    void onTextInputEnded() override { editing_.reset(); }

    std::optional<SDL_Rect> textInputArea() const override
    {
        return SDL_Rect{ text_x_, text_y_, font_size_ * 15, font_size_ };
    }

    virtual void draw() override;

    auto& setText(this auto& self, const std::string& text)
    {
        auto& input = static_cast<TextInput&>(self);
        input.text_ = text;
        input.editing_.reset();
        return self;
    }

    std::string getText() { return text_; }

    virtual void setInputPosition(int x, int y);

    auto& setTextColor(this auto& self, Color color)
    {
        static_cast<TextInput&>(self).color_ = color;
        return self;
    }

protected:
    void drawInputText(SDL_Rect area, Color color);
    TextInputState editing_;
    std::string title_;
    int text_x_ = 0, text_y_ = 0;
    Color color_ = { 32, 32, 32, 255 };
};

class InputBox : public UiScreen<int, TextInput>
{
public:
    explicit InputBox(const std::string& title = { }, int fontSize = 20) : UiScreen(title, fontSize)
    {
        onClick(*this, resultAction(0));
        onBack(resultAction(-1));
    }
};
