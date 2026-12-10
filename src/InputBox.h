#ifndef KYS_SRC_INPUT_BOX_H
#define KYS_SRC_INPUT_BOX_H

#include "TextBox.h"
#include "TextInputState.h"

class TextInput : public TextBox
{
public:
    bool onTextInputEvent(EngineEvent& event) override;
    void onTextInputEnded() override { editing_.reset(); }

    std::optional<UiRect> textInputArea() const override = 0;

    auto& setText(this auto& self, const std::string& text)
    {
        auto& input = static_cast<TextInput&>(self);
        input.text_ = text;
        input.editing_.reset();
        return self;
    }

protected:
    void drawInputText(UiRect area, Color color);
    TextInputState editing_;
};

class InputBox : public UiScreen<std::optional<std::string>, TextInput>
{
public:
    explicit InputBox(std::string title, int fontSize = 24, std::string confirmLabel = "確認");

private:
    void draw() override;
    std::optional<UiRect> textInputArea() const override;
    std::string title_;
};

#endif // KYS_SRC_INPUT_BOX_H
