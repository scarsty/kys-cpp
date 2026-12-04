#include "ChangelogView.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiFlow.h"

namespace
{
using namespace KysChess::ChessUiStyle;

constexpr UiRect titleFrame{ 80, 32, 1120, 64 };
constexpr UiRect versionsPanel{ 80, 108, 248, 580 };
constexpr UiRect releasePanel{ 340, 108, 860, 580 };
constexpr UiRect versionsFrame{ 96, 160, 196, 504 };
constexpr UiRect bodyFrame{ 364, 208, 792, 456 };
constexpr UiRect backFrame{ 1016, 42, 160, 44 };
constexpr int versionRowHeight = 56;

void drawPanel(UiRect frame)
{
    panel(frame.x, frame.y, frame.w, frame.h, modalFill);
}
}    //namespace

class ChangelogView::VersionList final : public UiChoiceList
{
    bool onNavigate(UiNavigation navigation) override
    {
        switch (navigation.action)
        {
        case UiNavigation::Up:
        case UiNavigation::Down:
            return UiChoiceList::onNavigate(navigation);
        case UiNavigation::First:
            select(0);
            return true;
        case UiNavigation::Last:
            select(choiceCount() - 1);
            return true;
        case UiNavigation::PageUp:
        case UiNavigation::PageDown:
        {
            const int pageSize = versionsFrame.h / versionRowHeight;
            select(std::clamp(selected() + navigation.step() * pageSize, 0, choiceCount() - 1));
            return true;
        }
        default:
            return false;
        }
    }
};

ChangelogView::ChangelogView(ChangelogData data) : data_(std::move(data))
{
    setBackgroundPolicy(UiBackground::None);
    setFocusNavigation(UiFocusDirection::Horizontal);
    if (!data_.releases.empty())
    {
        versions_ = addChild<VersionList>();
        versions_->layoutChoices(versionsFrame, static_cast<int>(data_.releases.size()), versionRowHeight);
        body_ = addChild<UiScrollArea>(UiScrollArea::Keys::Vertical);
        versions_->focus();
    }
    back_ = addChild<UiRegion>(backFrame);
    auto close = resultAction(0);
    back_->onClick(close);
    onBack(std::move(close));
}

void ChangelogView::layout()
{
    if (!versions_ || displayedRelease_ == versions_->selected())
    {
        return;
    }

    displayedRelease_ = versions_->selected();
    rows_.clear();
    int y = 4;
    for (const auto& entry : data_.releases[displayedRelease_].lines)
    {
        const bool category = entry.kind == ChangelogLineKind::Category;
        const bool bullet = entry.kind == ChangelogLineKind::Bullet;
        const int x = category ? 0 : bullet ? 26 + std::min(entry.indent, 16) * 5 : 8;
        const int size = category ? Type::sectionTitle : Type::body;
        const int width = bodyFrame.w - x;
        const int textWidth = width - (category ? 32 : 10);
        auto lines = KysChess::wrapDisplayText(entry.text, textWidth * 2 / size, true,
            KysChess::DisplayTextWrapping::Prose);
        const int height = int(lines.size()) * (size + 6) + (category ? 12 : 0);
        if (category && !rows_.empty())
        {
            y += 10;
        }
        rows_.push_back({ entry.kind, std::move(lines), { x, y, width, height } });
        y += height + (category ? 10 : 4);
    }
    body_->layout(bodyFrame, { bodyFrame.w, y });
    body_->scrollBy({ 0, -body_->offset().y });
}

void ChangelogView::draw()
{
    auto background = canvasScrim;
    background.a = 255;
    UIRenderer::getInstance()->fillColor(background, 0, 0, 1280, 720);
    drawPanel(titleFrame);
    label("更新日誌", Type::pageTitle, titleFrame.x + 24, titleFrame.y + 20, gold, 320);
    controlButton(backFrame, "返回", Type::body, back_->interaction(), Icon::Left);
    if (versions_)
    {
        drawVersions();
        drawRelease();
    }
    else
    {
        const UiRect emptyFrame{ titleFrame.x, releasePanel.y, titleFrame.w, releasePanel.h };
        drawPanel(emptyFrame);
        label(data_.error.empty() ? "目前沒有更新內容。" : data_.error,
            Type::body, emptyFrame.x + 24, emptyFrame.y + 24, muted, emptyFrame.w - 48);
    }
}

void ChangelogView::drawVersions()
{
    drawPanel(versionsPanel);
    label("版本", Type::metadata, versionsFrame.x + 8, versionsPanel.y + 18, muted, versionsFrame.w - 8);

    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    const bool pointerInList = versionsFrame.contains(pointer);
    auto* renderer = UIRenderer::getInstance();
    renderer->pushClip(versionsFrame);
    const int offset = static_cast<int>(versions_->offset().y);
    for (int index = versions_->firstVisible(); index < data_.releases.size(); ++index)
    {
        const int y = versionsFrame.y + index * versionRowHeight - offset;
        if (y >= versionsFrame.y + versionsFrame.h)
        {
            break;
        }
        const auto& entry = data_.releases[index];
        const bool selected = index == displayedRelease_;
        const UiRect row{ versionsFrame.x + 2, y + 2, versionsFrame.w - 4, versionRowHeight - 4 };
        controlSurface(row, { .hovered = pointerInList && row.contains(pointer), .selected = selected,
            .focused = selected && versions_->hasKeyboardFocus() });
        const int titleY = row.y + (entry.date.empty() ? 17 : 7);
        label(entry.title, Type::body, row.x + 12, titleY, selected ? gold : ink, row.w - 24);
        if (!entry.date.empty())
        {
            label(entry.date, Type::metadata, row.x + 12, row.y + 28, muted, row.w - 24);
        }
    }
    renderer->popClip();
    versions_->drawScrollbars();
}

void ChangelogView::drawRelease()
{
    drawPanel(releasePanel);
    const auto& entry = data_.releases[displayedRelease_];
    label(entry.title, 30, bodyFrame.x + 8, releasePanel.y + (entry.date.empty() ? 31 : 20), gold, bodyFrame.w - 16);
    if (!entry.date.empty())
    {
        label(entry.date, Type::metadata, bodyFrame.x + 8, releasePanel.y + 55, muted, bodyFrame.w - 16);
    }

    auto* renderer = UIRenderer::getInstance();
    renderer->fillColor(line, bodyFrame.x, bodyFrame.y - 12, bodyFrame.w + 20, 1);
    if (body_->hasKeyboardFocus())
    {
        renderer->drawRoundedRect(focusLine, bodyFrame.x - 3, bodyFrame.y - 3,
            bodyFrame.w + 26, bodyFrame.h + 6, Spacing::controlCorner);
    }
    renderer->pushClip(bodyFrame);
    const int offset = static_cast<int>(body_->offset().y);
    for (const auto& row : rows_)
    {
        const int y = bodyFrame.y + row.frame.y - offset;
        if (y + row.frame.h <= bodyFrame.y)
        {
            continue;
        }
        if (y >= bodyFrame.y + bodyFrame.h)
        {
            break;
        }
        const int x = bodyFrame.x + row.frame.x;
        const bool category = row.kind == ChangelogLineKind::Category;
        if (category)
        {
            panel(x, y, row.frame.w, row.frame.h, activeFill);
            renderer->fillColor(gold, x + 6, y + 7, 2, row.frame.h - 14);
        }
        else if (row.kind == ChangelogLineKind::Bullet)
        {
            renderer->fillColor(row.frame.x > 26 ? muted : gold, x - 13, y + 8, 4, 4);
        }
        const int size = category ? Type::sectionTitle : Type::body;
        int textY = y + (category ? 6 : 0);
        for (const auto& text : row.lines)
        {
            Font::getInstance()->draw(text, size, x + (category ? 16 : 0), textY, category ? gold : ink);
            textY += size + 6;
        }
    }
    renderer->popClip();
    body_->drawScrollbars();
}
