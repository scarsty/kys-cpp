#include "ChangelogView.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiFlow.h"

namespace
{
constexpr SDL_Rect panelFrame{ 96, 28, 1088, 664 };
constexpr SDL_Rect bodyFrame{ 120, 100, 1020, 508 };
constexpr SDL_Rect backFrame{ 936, 624, 224, 44 };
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
    body_ = addChild<UiScrollArea>();
    body_->layout(bodyFrame, {float(bodyFrame.w), float(y + 16)});
    actions_ = addChild<UiFocusGroup>(UiFocusGroup::Direction::Horizontal);
    forceActiveChild(actions_->getTag());
    back_ = actions_->addChild<UiRegion>();
    actions_->forceActiveChild(0);
    back_->setFrame(backFrame);
    auto close = ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            co_await complete(0);
            co_return;
        });
    onClick(*back_, close);
    onDismiss(std::move(close));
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
        const int y = bodyFrame.y + row.y - int(body_->offset().y);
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
    body_->drawScrollbars();
    controlSurface(backFrame, back_->interaction());
    controlLabel(backFrame, "返回", 18, ink, Icon::Left);
}
