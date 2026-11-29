#pragma once

#include "TextBox.h"
#include <memory>
#include <string>

class Menu;

class InputBox : public TextBox
{
public:
    InputBox();
    InputBox(const std::string& title, int font_size);
    virtual ~InputBox();
    void setTitle(const std::string& t) { title_ = t; }

    void onInput(EngineEvent& e, UiActions& actions) override;

    virtual void draw() override;
    void setText(const std::string& text) { text_ = text; }
    std::string  getText() { return text_; };
    virtual void setInputPosition(int x, int y);
    void setActionButtons(bool enabled);
    void setTextColor(Color c) { color_ = c; }

    virtual void onPressedCancel() override { exitWithResult(-1); }
    virtual void onConfirm(UiActions& actions, UiFlow& ui) override;
    virtual UiTask<void> onEntrance() override;
    void onInputFocus(bool focused) override;

protected:
    std::string title_;
    int text_x_ = 0, text_y_ = 0;
    Color color_ = { 32, 32, 32, 255 };
    std::shared_ptr<Menu> action_menu_;
};
