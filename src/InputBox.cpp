#include "InputBox.h"
#include "Engine.h"
#include "Font.h"
#include "UiFlow.h"

InputBox::InputBox()
{
}

InputBox::InputBox(const std::string& title, int font_size) :
    title_(title)
{
    font_size_ = font_size;
}

InputBox::~InputBox()
{
}

bool InputBox::onEvent(EngineEvent& e)
{
    switch (e.type)
    {
    case EVENT_TEXT_INPUT:
    {
        text_ += e.text.text;
        return true;
    }
    case EVENT_TEXT_EDITING:
    {
        //看起来不太正常，待查
        //auto composition = e.edit.text;
        //auto cursor = e.edit.start;
        //auto selection_len = e.edit.length;
        //LOG("editing %s\n", e.edit.text);
        break;
    }
    case EVENT_KEY_DOWN:
        if (e.key.key == K_BACKSPACE)
        {
            if (text_.size() >= 1)
            {
                uint8_t c = text_.back();
                text_.pop_back();
                if (c >= 128 && text_.size() >= 2 && uint8_t(text_.back()) >= 128)
                {
                    text_.pop_back();
                    text_.pop_back();
                }
            }
            for (auto* owner = parent(); owner; owner = owner->parent())
            {
                owner->onTextEdited();
            }
            return true;
        }
        break;
    case EVENT_KEY_UP:
        if (e.key.key == K_RETURN)
        {
            //if (!text_.empty())
            //{
            return completeFromInput(0);
            //}
        }
        break;
    }
    return false;
}

void InputBox::draw()
{
    Color draw_color = color_;
    if (Engine::uiStyle() == 1 && draw_color.r < 64 && draw_color.g < 64 && draw_color.b < 64)
    {
        draw_color = { 240, 230, 210, 255 };
    }
    Font::getInstance()->drawWithBox(title_, font_size_, x_, y_, draw_color, 255);
    Font::getInstance()->drawWithBox(text_ + "_", font_size_, text_x_, text_y_, draw_color, 255);
}

void InputBox::setInputPosition(int x, int y)
{
    x_ = x;
    y_ = y;
    text_x_ = x;
    text_y_ = y + font_size_ * 1.5;
}

UiTask<int> InputBox::run(UiFlow& ui)
{
    auto& view = *this;
    co_return co_await ui.run(view);
}
