#include "BattleLogView.h"
#include "BattleLogPresenter.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include <array>
#include <cmath>
#include <format>

namespace
{
using namespace KysChess::ChessUiStyle;
constexpr SDL_Rect frame{ 24, 24, 1232, 672 };
constexpr SDL_Rect body{ 48, 180, 1184, 428 };
constexpr SDL_Rect viewport{ body.x, body.y, body.w - 20, body.h - 20 };
constexpr int rowHeight = 28;
constexpr int popupRowHeight = 40;
constexpr std::array<SDL_Rect, 7> controls{ { { 48, 124, 312, 44 }, { 372, 124, 312, 44 }, { 696, 124, 312, 44 }, { 1020, 124, 212, 44 }, { 48, 632, 200, 44 }, { 264, 632, 200, 44 }, { 1008, 632, 224, 44 } } };
constexpr std::array categories{
    BattleLogEntryCategory::Any, BattleLogEntryCategory::Damage, BattleLogEntryCategory::Heal,
    BattleLogEntryCategory::Status, BattleLogEntryCategory::Cast, BattleLogEntryCategory::ProjectileCancel,
    BattleLogEntryCategory::Lifecycle, BattleLogEntryCategory::BattleEnd
};
constexpr std::array categoryLabels{ "全部類型", "傷害", "治療", "狀態", "施放", "彈道取消", "擊倒", "戰鬥結束" };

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
    case Tone::ProjectileId:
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
    body_ = std::make_shared<UiScrollArea>(UiScrollArea::Keys::Pages);
    addChild(body_);
    body_->setFollowLatest(model_.live);
    for (int index = 0; index < controls.size(); ++index)
    {
        auto button = addChild<UiRegion>();
        button->setFrame(controls[index]);
        onClick(*button, ui::co_invoke([this, index](UiFlow) -> UiTask<void> {
            focused_ = index;
            activate(index);
            co_return;
        }));
        buttons_.push_back(std::move(button));
    }
    popupShield_ = addChild<UiRegion>();
    popupShield_->setSize(1280, 720);
    popupList_ = popupShield_->addChild<UiChoiceList>();
    onClick(*popupShield_, ui::co_invoke([this](UiFlow) -> UiTask<void> {
        popup_ = -1;
        popupShield_->setVisible(false);
        ++revision_;
        co_return;
    }));
    onClick(*popupList_, ui::co_invoke([this](UiFlow) -> UiTask<void> {
        selectFilter(popupList_->selected());
        co_return;
    }));
    popupShield_->setVisible(false);
    rebuildEntries();
}

void BattleLogView::update(BattleLogViewModel model)
{
    if (model_.paused != model.paused || model_.finished != model.finished || model_.live != model.live)
    {
        ++revision_;
    }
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
    body_->layout(viewport, {float(width), float(visible_.size() * rowHeight + 16)});
    for (int index = 0; index < buttons_.size(); ++index)
    {
        buttons_[index]->setVisible((model_.live || (index != 4 && index != 5)) && !(index == 5 && model_.finished));
    }
}

SDL_Rect BattleLogView::popupFrame() const
{
    assert(popup_ >= 0 && popup_ < 3);
    return { controls[popup_].x, controls[popup_].y + controls[popup_].h + 4,
             controls[popup_].w, std::min(8, int(options_.size())) * popupRowHeight };
}

void BattleLogView::openFilter(int filter)
{
    popup_ = filter;
    options_.clear();
    int selected{ };
    if (filter < 2)
    {
        options_.emplace_back(-1, filter == 0 ? "全部我方" : "全部敵方");
        const auto& rows = filter == 0 ? model_.allies : model_.enemies;
        for (const auto& row : rows)
        {
            options_.emplace_back(row.id, row.name);
        }
        selected = filter == 0 ? filter_.allyUnitId : filter_.enemyUnitId;
    }
    else
    {
        for (std::size_t i = 0; i < categories.size(); ++i)
        {
            options_.emplace_back(static_cast<int>(categories[i]), categoryLabels[i]);
        }
        selected = static_cast<int>(filter_.category);
    }
    int popupSelection =
        int(std::ranges::find(options_, selected, [](const auto &option) { return option.first; }) - options_.begin());
    if (popupSelection == options_.size())
    {
        popupSelection = 0;
    }
    popupList_->layoutChoices(popupFrame(), int(options_.size()), popupRowHeight);
    popupList_->select(popupSelection);
    popupShield_->setVisible(true);
    ++revision_;
}

void BattleLogView::selectFilter(int option)
{
    assert(option >= 0 && option < options_.size());
    const int id = options_[option].first;
    if (popup_ == 0)
    {
        filter_.allyUnitId = id;
    }
    else if (popup_ == 1)
    {
        filter_.enemyUnitId = id;
    }
    else
    {
        filter_.category = static_cast<BattleLogEntryCategory>(id);
    }
    popup_ = -1;
    popupShield_->setVisible(false);
    ++revision_;
    rebuildEntries();
}

void BattleLogView::activate(int control)
{
    if (control < 3)
    {
        openFilter(control);
        return;
    }
    switch (control)
    {
    case 3:
        setFilter({ });
        break;
    case 4:
        setFollowLatest(!followingLatest());
        break;
    case 5:
        if (model_.live && !model_.finished)
        {
            commands_.publish(model_.paused ? BattleLogCommand::Resume : BattleLogCommand::Pause);
        }
        break;
    case 6:
        commands_.publish(BattleLogCommand::Close);
        break;
    }
}

void BattleLogView::draw()
{
    using namespace KysChess::ChessUiStyle;
    Engine::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    panel(frame.x, frame.y, frame.w, frame.h, model_.live ? panelFill : modalFill);
    label(model_.title.empty() ? "本場戰鬥日誌" : model_.title, 24, 48, 44, gold, 1184);
    label(std::format("{} · {} 幀 · {} 筆記錄", model_.resultText, model_.totalFrames, visible_.size()),
          16, 48, 84, muted, 1184);
    auto roleLabel = [&](const auto& rows, int id, const std::string& fallback)
    {
        const auto found = std::ranges::find(rows, id, &BattleLogRoleFilterRow::id);
        return found == rows.end() ? fallback : found->name;
    };
    const std::array<std::string, 7> labels{"我方：" + roleLabel(model_.allies, filter_.allyUnitId, "全部"),
                                            "敵方：" + roleLabel(model_.enemies, filter_.enemyUnitId, "全部"),
                                            categoryLabels[static_cast<std::size_t>(filter_.category)],
                                            "重設篩選",
                                            followingLatest() ? "✓ 追蹤最新" : "追蹤最新",
                                            model_.paused ? "繼續戰鬥" : "暫停戰鬥",
                                            model_.live ? "關閉日誌" : "返回總覽"};
    for (int index = 0; index < controls.size(); ++index)
    {
        if ((index == 4 || index == 5) && !model_.live)
        {
            continue;
        }
        const bool disabled = index == 5 && model_.finished;
        controlSurface(controls[index], {.hovered = !disabled && (buttons_[index]->mouseIn() ||
                                                                  buttons_[index]->getState() == NodePress),
                                         .selected = index == 4 && followingLatest(),
                                         .focused = focused_ == index && popup_ < 0,
                                         .disabled = disabled});
        controlLabel(controls[index], labels[index], 18, disabled ? muted : ink);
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
            const SDL_Rect option{popup.x, popup.y + index * popupRowHeight - int(popupList_->offset().y), popup.w,
                                  popupRowHeight};
            controlSurface(option, {.hovered = hovered == index, .selected = popupList_->selected() == index});
            controlLabel(option, options_[index].second, 18, ink);
        }
        renderer->popClip();
        popupList_->drawScrollbars();
    }
}

Widget *BattleLogView::focusedChild()
{
    return popup_ >= 0 ? static_cast<Widget *>(popupList_.get()) : nullptr;
}

bool BattleLogView::onNavigate(UiNavigation navigation)
{
    if (body_->onNavigate(navigation))
        return true;
    if (!navigation.dx() && !navigation.dy() && navigation.action != UiNavigation::Next &&
        navigation.action != UiNavigation::Previous)
        return false;
    focused_ = nextUiFocus(focused_, int(controls.size()), navigation.step(),
                           [this](int index) { return buttons_[index]->getVisible(); });
    return true;
}

bool BattleLogView::onConfirm()
{
    return Widget::activate(ui::co_invoke([this](UiFlow) -> UiTask<void> {
        if (popup_ >= 0)
            selectFilter(popupList_->selected());
        else
            activate(focused_);
        co_return;
    }));
}

bool BattleLogView::onCancel()
{
    return Widget::activate(ui::co_invoke([this](UiFlow) -> UiTask<void> {
        if (popup_ >= 0)
        {
            popup_ = -1;
            popupShield_->setVisible(false);
            ++revision_;
        }
        else
            commands_.publish(BattleLogCommand::Close);
        co_return;
    }));
}
