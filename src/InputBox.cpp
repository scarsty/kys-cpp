#include "InputBox.h"
#include "Engine.h"
#include "Font.h"
#include "UIRenderer.h"
#include "UiFlow.h"

TextInput::TextInput(const std::string& title, int font_size) :
    title_(title)
{
    font_size_ = font_size;
}

bool TextInput::onEvent(EngineEvent& e)
{
    const auto change = editing_.handle(text_, e);
    if (change == TextInputState::Change::Committed)
    {
        notifyValueChanged();
    }
    return change != TextInputState::Change::Ignored;
}

void TextInput::draw()
{
    Color draw_color = color_;
    if (Engine::uiStyle() == 1 && draw_color.r < 64 && draw_color.g < 64 && draw_color.b < 64)
    {
        draw_color = { 240, 230, 210, 255 };
    }
    Font::getInstance()->drawWithBox(title_, font_size_, x_, y_, draw_color, 255);
    Font::getInstance()->drawWithBox(text_ + editing_.composition, font_size_, text_x_, text_y_, draw_color, 0);
    drawInputText(*textInputArea(), draw_color);
}

void TextInput::drawInputText(SDL_Rect area, Color draw_color)
{
    auto* font = Font::getInstance();
    auto* renderer = UIRenderer::getInstance();
    const auto displayed = text_ + editing_.composition;
    const int width = Font::getTextDrawSize(displayed) * font_size_ / 2 + 4;
    const int offset = std::max(0, width - area.w);
    renderer->pushClip(area);
    const int start = area.x - offset;
    font->draw(text_, font_size_, start, area.y, draw_color);
    const int preeditX = start + Font::getTextDrawSize(text_) * font_size_ / 2;
    const Color preedit{ 80, 190, 210, 255 };
    font->draw(editing_.composition, font_size_, preeditX, area.y, preedit);
    auto position = [&](std::size_t bytes)
    {
        return preeditX + Font::getTextDrawSize(editing_.composition.substr(0, bytes)) * font_size_ / 2;
    };
    if (!editing_.composition.empty())
    {
        const int end = position(editing_.composition.size());
        renderer->drawLine(preedit, { float(preeditX), float(area.y + font_size_ - 1) }, { float(end), float(area.y + font_size_ - 1) });
        if (editing_.selectionEnd > editing_.cursor)
        {
            renderer->fillColor({ 80, 190, 210, 64 }, position(editing_.cursor), area.y, position(editing_.selectionEnd) - position(editing_.cursor), font_size_);
        }
    }
    if (textInputActive())
    {
        renderer->drawLine(draw_color, { float(position(editing_.cursor)), float(area.y) }, { float(position(editing_.cursor)), float(area.y + font_size_ - 1) });
    }
    renderer->popClip();
}

void TextInput::setInputPosition(int x, int y)
{
    x_ = x;
    y_ = y;
    text_x_ = x;
    text_y_ = y + font_size_ * 1.5;
}
