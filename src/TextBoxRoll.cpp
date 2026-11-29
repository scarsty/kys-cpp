#include "TextBoxRoll.h"
#include "Font.h"
#include "GameUtil.h"

TextBoxRoll::TextBoxRoll()
{
}

TextBoxRoll::~TextBoxRoll()
{
}

void TextBoxRoll::draw()
{
    int x = x_, y = y_;
    int i = -1, line_count = 0;    //初值
    for (auto& line : texts_)
    {
        i++;
        if (i < begin_line_)
        {
            continue;
        }
        if (roll_line_ > 0 && line_count >= roll_line_)
        {
            break;
        }
        for (auto& color_text : line)
        {
            Font::getInstance()->draw(color_text.second, font_size_, x, y, color_text.first, color_text.first.a);
            x += font_size_ / 2 * color_text.second.length();
        }
        line_count++;
        x = x_;
        y += font_size_;
    }
}

UiTask<void> TextBoxRoll::dealEvent(EngineEvent& e)
{
    if (roll_line_ <= 0)
    {
        return boost::cobalt::noop{};
    }
    switch (e.type)
    {
    case EVENT_MOUSE_WHEEL:
        if (e.wheel.y < 0)
        {
            begin_line_++;
        }
        else
        {
            begin_line_--;
        }
        break;
    default:
        break;
    }
    begin_line_ = GameUtil::clamp(begin_line_, 0, int(texts_.size() - roll_line_));
    return boost::cobalt::noop{};
}
