#include "TextBox.h"

void TextBox::setFontSizeImpl(int size)
{
    font_size_ = size;
    if (resize_with_text_)
    {
        w_ = font_size_ * Font::getTextDrawSize(text_) / 2;
        h_ = font_size_;
    }
}

void TextBox::setTextImpl(std::string text)
{
    text_ = std::move(text);
    if (resize_with_text_)
    {
        w_ = font_size_ * Font::getTextDrawSize(text_) / 2;
        h_ = font_size_;
    }
}
