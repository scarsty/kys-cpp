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
    explicit InputBox(const std::string& title = { }, int fontSize = 20) : UiScreen(title, fontSize)
    {
        onClick(*this, [this](UiFlow)
            {
                return complete(0);
            });
        auto dismissAction = [this](UiFlow)
        {
            return complete(-1);
        };
        onDismiss(dismissAction);
        onContextMenu(std::move(dismissAction));
    }

    UiTask<int> run(UiFlow& ui) { return ui.choose(*this); }
};
