#pragma once
#include "UiFlow.h"

#include "TextBox.h"
#include <string>

class InputBox : public TextBox
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    InputBox();
    InputBox(const std::string& title, int font_size);
    virtual ~InputBox();
    void setTitle(const std::string& t) { title_ = t; }

    void onEvent(EngineEvent& e) override;
    std::optional<SDL_Rect> textInputArea() const override
    {
        return SDL_Rect{ text_x_, text_y_, font_size_ * 15, font_size_ };
    }

    virtual void draw() override;
    void setText(const std::string& text) { text_ = text; }
    std::string  getText() { return text_; };
    virtual void setInputPosition(int x, int y);
    void setTextColor(Color c) { color_ = c; }

    virtual bool onCancel() override
    {
        decisions_.publish(-1);
        return true;
    }
    bool onConfirm() override
    {
        return false;
    }

protected:
    std::string title_;
    int text_x_ = 0, text_y_ = 0;
    Color color_ = { 32, 32, 32, 255 };
};
