#ifndef KYS_SRC_TEXT_BOX_H
#define KYS_SRC_TEXT_BOX_H

#include "Font.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include "Widget.h"

class TextBox : public Widget
{
public:
    auto& setFontSize(this auto& self, int size)
    {
        static_cast<TextBox&>(self).setFontSizeImpl(size);
        return self;
    }

    auto& setText(this auto& self, std::string text)
    {
        static_cast<TextBox&>(self).setTextImpl(std::move(text));
        return self;
    }

    std::string getText() const { return text_; }

    auto& setTextColor(this auto& self, Color color)
    {
        static_cast<TextBox&>(self).color_normal_ = color;
        return self;
    }

  protected:
      std::string text_;
      int font_size_ = 20;
      Color color_normal_ = { 240, 230, 210, 255 };

      bool resize_with_text_ = false;

  private:
      void setFontSizeImpl(int size);
      void setTextImpl(std::string text);
};

class DismissibleTextBox : public UiScreen<int, TextBox>
{
public:
    DismissibleTextBox()
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        addChild<UiCanvasRegion>();
        onClick(resultAction(0));
        onBack(resultAction(-1));
    }
};

#endif // KYS_SRC_TEXT_BOX_H
