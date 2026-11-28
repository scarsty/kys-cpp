#include "InputBox.h"
#include "Button.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "Font.h"
#include "UIRenderer.h"
#include "UiFlow.h"

bool TextInput::onTextInputEvent(EngineEvent& e)
{
    return editing_.handle(text_, e) != TextInputState::Change::Ignored;
}

void TextInput::drawInputText(UiRect area, Color draw_color)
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

InputBox::InputBox(std::string title, int fontSize, std::string confirmLabel) : title_(std::move(title))
{
    using namespace KysChess::ChessUiStyle;
    setBackgroundPolicy(UiBackground::SceneOnly);
    setFontSize(fontSize);
    const auto accept = [this]
    {
        return complete(text_);
    };
    const auto dismiss = resultAction(std::nullopt);
    onClick(accept);
    onBack(dismiss);
    const auto footer = actionFooter(modalFrame());
    auto* cancel = addChild<Button>();
    cancel->setText("取消").setFontSize(18).setFlatStyle(footer.leading.w, footer.leading.h).setPosition(footer.leading.x, footer.leading.y);
    cancel->onClick(dismiss);
    auto* confirm = addChild<Button>();
    confirm->setText(std::move(confirmLabel)).setFontSize(18).setFlatStyle(footer.trailing.w, footer.trailing.h).setPosition(footer.trailing.x, footer.trailing.y).setFlatPrimary(true);
    confirm->onClick(accept);
    focusChild(1);
}

void InputBox::draw()
{
    using namespace KysChess::ChessUiStyle;
    const auto frame = modalFrame();
    UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    modalShell(frame, title_);
    controlSurface({ frame.x + 24, frame.y + 72, frame.w - 48, 56 }, { .focused = true });
    drawInputText(*textInputArea(), color_normal_);
}

std::optional<UiRect> InputBox::textInputArea() const
{
    const auto frame = KysChess::ChessUiStyle::modalFrame();
    return UiRect{ frame.x + 40, frame.y + 84, frame.w - 80, font_size_ };
}
