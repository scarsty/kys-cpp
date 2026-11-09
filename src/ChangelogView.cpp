#include "ChangelogView.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiScrollBar.h"

namespace
{
constexpr SDL_Rect panelFrame{ 96, 28, 1088, 664 };
constexpr SDL_Rect bodyFrame{ 120, 100, 1020, 508 };
constexpr SDL_Rect backFrame{ 936, 624, 224, 44 };
bool contains(SDL_Rect frame, SDL_FPoint point)
{
    return point.x >= frame.x && point.x < frame.x + frame.w
        && point.y >= frame.y && point.y < frame.y + frame.h;
}
}    //namespace

ChangelogView::ChangelogView(ChangelogData data) : data_(std::move(data))
{
    int y{ };
    auto append = [&](const ChangelogLine& line)
    {
        const int size = line.headingLevel ? 22 : 18;
        const int indent = line.bulletIndent < 0 ? 0 : 16 + line.bulletIndent * 20;
        const auto text = line.bulletIndent < 0 ? line.text : "• " + line.text;
        for (const auto& row : KysChess::wrapDisplayText(text, (bodyFrame.w - indent - 24) * 2 / size, false))
        {
            rows_.push_back({ row, size, indent, y, line.headingLevel > 0 });
            y += size + 8;
        }
        y += line.text.empty() ? 12 : line.headingLevel ? 12 :
                                                          4;
    };
    if (!data_.error.empty())
    {
        append({ 0, -1, data_.error });
    }
    for (const auto& line : data_.lines)
    {
        append(line);
    }
    scroll_.layout(bodyFrame, { float(bodyFrame.w), float(y + 16) });
}

void ChangelogView::draw()
{
    using namespace KysChess::ChessUiStyle;
    Engine::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    panel(panelFrame.x, panelFrame.y, panelFrame.w, panelFrame.h, modalFill);
    label(data_.title, 24, panelFrame.x + 24, panelFrame.y + 24, gold, panelFrame.w - 48);
    auto* renderer = UIRenderer::getInstance();
    renderer->pushClip(bodyFrame);
    for (const auto& row : rows_)
    {
        const int y = bodyFrame.y + row.y - int(scroll_.offset().y);
        if (y + row.size < bodyFrame.y)
        {
            continue;
        }
        if (y >= bodyFrame.y + bodyFrame.h)
        {
            break;
        }
        Font::getInstance()->draw(row.text, row.size, bodyFrame.x + row.indent, y,
                                  row.heading ? gold : ink);
    }
    renderer->popClip();
    drawUiScrollbars(scroll_);
    const bool hovered = contains(backFrame, PointerInput::instance().logicalPointerUiPosition());
    controlSurface(backFrame, { .hovered = hovered || backPressed_, .focused = true });
    controlLabel(backFrame, "返回", 18, ink, Icon::Left);
}

void ChangelogView::onEvent(EngineEvent& event)
{
    if (event.type != EVENT_KEY_DOWN)
    {
        return;
    }
    if (event.key.key == K_DOWN)
    {
        scroll_.scrollBy({ 0, 30 });
    }
    if (event.key.key == K_UP)
    {
        scroll_.scrollBy({ 0, -30 });
    }
    if (event.key.key == SDLK_PAGEDOWN)
    {
        scroll_.scrollBy({ 0, float(bodyFrame.h - 30) });
    }
    if (event.key.key == SDLK_PAGEUP)
    {
        scroll_.scrollBy({ 0, float(30 - bodyFrame.h) });
    }
}

Widget::PointerResult ChangelogView::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        onPointerInputReset();
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::Wheel)
    {
        scroll_.scrollBy({ 0, -event.wheel.y * 36 });
        return PointerResult::Handled;
    }
    if (event.button != SDL_BUTTON_LEFT && event.phase != PointerPhase::Motion)
    {
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::ButtonDown)
    {
        backPressed_ = contains(backFrame, event.uiPosition);
        if (!scroll_.beginScrollbarDrag(event.uiPosition) && scroll_.contains(event.uiPosition))
        {
            scroll_.beginDrag(event.uiPosition);
        }
        return PointerResult::Captured;
    }
    if (event.phase == PointerPhase::Motion)
    {
        scroll_.drag(event.uiPosition);
    }
    if (event.phase == PointerPhase::ButtonUp)
    {
        const bool close = backPressed_ && contains(backFrame, event.uiPosition);
        onPointerInputReset();
        if (close)
        {
            decisions_.publish(0);
        }
    }
    return PointerResult::Handled;
}

void ChangelogView::onPointerInputReset()
{
    backPressed_ = false;
    scroll_.cancelDrag();
}
