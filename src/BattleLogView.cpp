#include "BattleLogView.h"
#include "ChessBattleTerms.h"
#include "BattleLogPresenter.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include "UiGeometry.h"
#include <array>
#include <cmath>
#include <format>

namespace
{
using namespace KysChess::ChessUiStyle;
constexpr UiRect frame{ 24, 24, 1232, 672 };
constexpr UiRect body{ 48, 132, 1184, 480 };
constexpr UiRect viewport{ body.x, body.y, body.w - 20, body.h - 20 };
constexpr int rowHeight = 28;
constexpr int popupRowHeight = 40;
constexpr std::array<UiRect, 13> controls{ {
    { 48, 80, 210, 40 },    // 0: Ally dropdown
    { 266, 80, 210, 40 },   // 1: Enemy dropdown
    { 488, 80, 74, 40 },    // 2: Category Any
    { 568, 80, 74, 40 },    // 3: Damage
    { 648, 80, 74, 40 },    // 4: Heal
    { 728, 80, 74, 40 },    // 5: Status
    { 808, 80, 74, 40 },    // 6: Cast
    { 888, 80, 74, 40 },    // 7: Lifecycle
    { 968, 80, 88, 40 },    // 8: BattleEnd
    { 1136, 80, 96, 40 },   // 9: Reset
    { 48, 632, 200, 44 },   // 10: Follow latest (live)
    { 264, 632, 200, 44 },  // 11: Pause (live)
    { 1008, 632, 224, 44 }, // 12: Close
} };
constexpr std::array categories{
    BattleLogEntryCategory::Any, BattleLogEntryCategory::Damage, BattleLogEntryCategory::Heal,
    BattleLogEntryCategory::Status, BattleLogEntryCategory::Cast,
    BattleLogEntryCategory::Lifecycle, BattleLogEntryCategory::BattleEnd
};
constexpr std::array categoryLabels{ "全部", "傷害", "治療", "狀態", "施放", "擊倒", "結束" };

Color segmentColor(KysChess::Battle::BattleLogTextTone tone)
{
    using Tone = KysChess::Battle::BattleLogTextTone;
    switch (tone)
    {
    case Tone::AllyName:
    case Tone::HealValue:
    case Tone::Positive:
        return positive;
    case Tone::EnemyName:
    case Tone::Negative:
        return negative;
    case Tone::SkillName:
    case Tone::ResourceValue:
        return context;
    case Tone::DamageValue:
    case Tone::FormulaValue:
    case Tone::SystemAccent:
        return gold;
    case Tone::DurationValue:
    case Tone::ShieldValue:
        return { 190, 166, 255, 255 };
    case Tone::FrameValue:
        return muted;
    default:
        return ink;
    }
}
}    //namespace

BattleLogView::BattleLogView(BattleLogViewModel model) : model_(std::move(model))
{
    body_ = addChild<UiScrollArea>(UiScrollArea::Keys::Pages);

    body_->setFollowLatest(model_.live);
    actions_ = addChild<UiFocusGroup>();
    actions_->focus();
    for (int index = 0; index < controls.size(); ++index)
    {
        auto button = actions_->addChild<UiRegion>(controls[index]);
        button->onClick([this, index]
            {
                return activateControl(index);
            });
    }
    actions_->focusChild(12);
    popupShield_ = addChild<UiRegion>(UiRect{ 0, 0, 1280, 720 });
    popupList_ = popupShield_->addChild<UiChoiceList>();
    popupShield_->onClick([this]
        {
            closeFilter();
        });
    popupList_->onClick([this]
        {
            selectFilter(popupList_->selected());
        });
    popupShield_->setVisible(false);
    onBack([this] -> UiTask<void>
        {
            if (popup_ >= 0)
            {
                closeFilter();
            }
            else
            {
                co_await complete(0);
            }
            co_return;
        });
    rebuildEntries();
}

void BattleLogView::update(BattleLogViewModel model)
{
    std::optional<std::uint64_t> anchor;
    const auto offset = body_->offset();
    if (!followingLatest() && !visible_.empty())
    {
        anchor = model_.entries[visible_[std::min(visible_.size() - 1, std::size_t(offset.y / rowHeight))]].sequence;
    }
    model_ = std::move(model);
    rebuildEntries();
    if (anchor)
    {
        auto row = std::ranges::find_if(visible_, [&](std::size_t index)
                                        {
                                            return model_.entries[index].sequence >= *anchor;
                                        });
        const float y = row == visible_.end() ? 0.0f : float(row - visible_.begin()) * rowHeight + std::fmod(offset.y, float(rowHeight));
        body_->scrollBy({0, y - body_->offset().y});
    }
}

void BattleLogView::setFilter(BattleLogFilter filter)
{
    filter_ = filter;
    rebuildEntries();
}
void BattleLogView::setFollowLatest(bool follow)
{
    body_->setFollowLatest(follow);
}

void BattleLogView::rebuildEntries()
{
    visible_.clear();
    int width = viewport.w;
    for (std::size_t index = 0; index < model_.entries.size(); ++index)
    {
        const auto& entry = model_.entries[index];
        if (!battleLogEntryMatchesFilter(entry, filter_))
        {
            continue;
        }
        visible_.push_back(index);
        width = std::max(width, Font::getTextDrawSize(entry.plainText()) * 9 + 32);
    }
    body_->layout(viewport, { width, int(visible_.size()) * rowHeight + 16 });
    const bool hasActiveFilter = filter_.allyUnitId >= 0 || filter_.enemyUnitId >= 0
        || filter_.category != BattleLogEntryCategory::Any;
    for (int index = 0; index < actions_->getChildCount(); ++index)
    {
        auto& button = *actions_->getChild(index);
        const bool visible = index == 9 ? hasActiveFilter : (model_.live || (index != 10 && index != 11));
        button.setVisible(visible).setEnabled(visible && !(index == 11 && model_.finished));
    }
}

UiRect BattleLogView::popupFrame() const
{
    assert(popup_ >= 0 && popup_ < 2);
    return { controls[popup_].x, controls[popup_].y + controls[popup_].h + 4,
             controls[popup_].w, std::min(8, int(options_.size())) * popupRowHeight };
}

void BattleLogView::openFilter(int filter)
{
    assert(filter == 0 || filter == 1);
    popup_ = filter;
    options_.clear();
    options_.emplace_back(-1, filter == 0 ? "全部我方" : "全部敵方");
    const auto& rows = filter == 0 ? model_.allies : model_.enemies;
    for (const auto& row : rows)
    {
        options_.emplace_back(row.id, row.name);
    }
    const int selected = filter == 0 ? filter_.allyUnitId : filter_.enemyUnitId;
    int popupSelection =
        int(std::ranges::find(options_, selected, [](const auto &option) { return option.first; }) - options_.begin());
    if (popupSelection == options_.size())
    {
        popupSelection = 0;
    }
    popupList_->layoutChoices(popupFrame(), int(options_.size()), popupRowHeight);
    popupList_->select(popupSelection);
    popupShield_->setVisible(true);
    popupList_->focus();
}

void BattleLogView::closeFilter()
{
    popup_ = -1;
    popupShield_->setVisible(false);
    actions_->focus();
}

void BattleLogView::selectFilter(int option)
{
    assert(option >= 0 && option < options_.size());
    const int id = options_[option].first;
    if (popup_ == 0)
    {
        filter_.allyUnitId = id;
    }
    else
    {
        filter_.enemyUnitId = id;
    }
    closeFilter();
    rebuildEntries();
}

UiTask<void> BattleLogView::activateControl(int control)
{
    if (control < 2)
    {
        openFilter(control);
        co_return;
    }
    if (control >= 2 && control <= 8)
    {
        filter_.category = categories[control - 2];
        rebuildEntries();
        co_return;
    }
    switch (control)
    {
    case 9:
        setFilter({ });
        break;
    case 10:
        setFollowLatest(!followingLatest());
        break;
    case 11:
        break;
    case 12:
        co_await complete(0);
        break;
    }
}

void BattleLogView::draw()
{
    using namespace KysChess::ChessUiStyle;
    UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    panel(frame.x, frame.y, frame.w, frame.h, model_.live ? panelFill : modalFill);
    const std::string title = model_.title.empty() ? "本場戰鬥日誌" : model_.title;
    label(title, 24, 48, 38, gold, 600);
    const std::string summary = std::format("{} · {} · {} 筆", model_.resultText,
        KysChess::BattleTerms::formatBattleSeconds(model_.totalFrames), visible_.size());
    const int summaryWidth = Font::getTextDrawSize(summary) * 16 / 2;
    label(summary, 16, frame.x + frame.w - 24 - summaryWidth, 44, muted, summaryWidth + 8);
    auto roleLabel = [&](const auto& rows, int id, const std::string& fallback)
    {
        const auto found = std::ranges::find(rows, id, &BattleLogRoleFilterRow::id);
        return found == rows.end() ? fallback : found->name;
    };
    const std::array<std::string, 13> labels{
        "我方：" + roleLabel(model_.allies, filter_.allyUnitId, "全部"),
        "敵方：" + roleLabel(model_.enemies, filter_.enemyUnitId, "全部"),
        categoryLabels[0], categoryLabels[1], categoryLabels[2], categoryLabels[3],
        categoryLabels[4], categoryLabels[5], categoryLabels[6],
        "重設",
        followingLatest() ? "✓ 追蹤最新" : "追蹤最新",
        model_.paused ? "繼續戰鬥" : "暫停戰鬥",
        model_.live ? "關閉日誌" : "返回總覽",
    };
    for (int index = 0; index < controls.size(); ++index)
    {
        auto& region = static_cast<UiRegion&>(*actions_->getChild(index));
        if (!region.getVisible())
        {
            continue;
        }
        auto state = region.interaction();
        state.selected = (index >= 2 && index <= 8 && filter_.category == categories[index - 2])
            || (index == 10 && followingLatest());
        if (popup_ >= 0)
            state.focused = false;
        controlSurface(controls[index], state);
        auto labelFrame = controls[index];
        if (index < 2)
        {
            const auto arrowFrame = UiGeometry::takeRight(labelFrame, 32);
            controlLabel(arrowFrame, {}, Type::metadata, ink, Icon::Down, muted, 16);
        }
        const int fontSize = index >= 2 && index <= 9 ? 16 : 18;
        controlLabel(labelFrame, labels[index], fontSize, controlText(state));
    }
    panel(body.x, body.y, body.w, body.h, quietFill);
    auto* renderer = UIRenderer::getInstance();
    renderer->pushClip(viewport);
    const auto offset = body_->offset();
    const int begin = std::max(0, int(offset.y) / rowHeight);
    const int end = std::min(int(visible_.size()), (int(offset.y) + viewport.h) / rowHeight + 1);
    for (int row = begin; row < end; ++row)
    {
        const auto& entry = model_.entries[visible_[row]];
        const int y = body.y + 8 + row * rowHeight - int(offset.y);
        int x = body.x + 12 - int(offset.x);
        if (entry.segments.empty())
        {
            Font::getInstance()->draw(entry.plainText(), 18, x, y, ink);
        }
        else
        {
            for (const auto& segment : entry.segments)
            {
                Font::getInstance()->draw(segment.text, 18, x, y, segmentColor(segment.tone));
                x += Font::getTextDrawSize(segment.text) * 9;
            }
        }
    }
    if (visible_.empty())
    {
        label("當前篩選下沒有符合的記錄。", 18, body.x + 16, body.y + 16, muted, body.w - 32);
    }
    renderer->popClip();
    body_->drawScrollbars();
    if (model_.omittedEntries > 0)
    {
        label(std::format("另有 {} 筆較早記錄未保留", model_.omittedEntries), 16, 488, 646, muted, 496);
    }
    if (popup_ >= 0)
    {
        const auto popup = popupFrame();
        panel(popup.x, popup.y, popup.w, popup.h, modalFill);
        renderer->pushClip(popup);
        const int first = popupList_->firstVisible();
        const int hovered = popupList_->indexAt(PointerInput::instance().logicalPointerUiPosition());
        for (int index = first; index < std::min(int(options_.size()), first + 9); ++index)
        {
            const UiRect option{ popup.x, popup.y + index * popupRowHeight - int(popupList_->offset().y), popup.w,
                popupRowHeight };
            controlSurface(option, {.hovered = hovered == index, .selected = popupList_->selected() == index});
            controlLabel(option, options_[index].second, 18, ink);
        }
        renderer->popClip();
        popupList_->drawScrollbars();
    }
}

bool BattleLogView::onNavigate(UiNavigation navigation)
{
    return body_->scroll(navigation);
}
