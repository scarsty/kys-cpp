#include "BattleLogView.h"
#include "BattleLogPresenter.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiScrollBar.h"
#include <array>
#include <format>
#include <cmath>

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

bool contains(SDL_Rect rect, SDL_FPoint point)
{
    return point.x >= rect.x && point.x < rect.x + rect.w
        && point.y >= rect.y && point.y < rect.y + rect.h;
}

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
    rebuildEntries();
}

void BattleLogView::update(BattleLogViewModel model)
{
    if (model_.paused != model.paused || model_.finished != model.finished || model_.live != model.live)
    {
        ++revision_;
    }
    std::optional<std::uint64_t> anchor;
    const auto offset = scroll_.offset();
    if (!followLatest_ && !visible_.empty())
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
        scroll_.scrollBy({ 0, y - scroll_.offset().y });
    }
}

void BattleLogView::setFilter(BattleLogFilter filter)
{
    filter_ = filter;
    rebuildEntries();
}
void BattleLogView::setFollowLatest(bool follow)
{
    followLatest_ = follow;
    if (follow)
    {
        scroll_.followBottom();
    }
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
    scroll_.layout(viewport, { float(width), float(visible_.size() * rowHeight + 16) });
    if (model_.live && followLatest_)
    {
        scroll_.followBottom();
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
    popupSelection_ = int(std::ranges::find(options_, selected,
                                            [](const auto& option)
                                            {
                                                return option.first;
                                            })
                          - options_.begin());
    if (popupSelection_ == options_.size())
    {
        popupSelection_ = 0;
    }
    popupFirst_ = std::clamp(popupSelection_ - 3, 0, std::max(0, int(options_.size()) - 8));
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
        setFollowLatest(!followLatest_);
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
    const std::array<std::string, 7> labels{
        "我方：" + roleLabel(model_.allies, filter_.allyUnitId, "全部"),
        "敵方：" + roleLabel(model_.enemies, filter_.enemyUnitId, "全部"),
        categoryLabels[static_cast<std::size_t>(filter_.category)], "重設篩選",
        followLatest_ ? "✓ 追蹤最新" : "追蹤最新", model_.paused ? "繼續戰鬥" : "暫停戰鬥",
        model_.live ? "關閉日誌" : "返回總覽"
    };
    const int hovered = hit(PointerInput::instance().logicalPointerUiPosition());
    for (int index = 0; index < controls.size(); ++index)
    {
        if ((index == 4 || index == 5) && !model_.live)
        {
            continue;
        }
        const bool disabled = index == 5 && model_.finished;
        controlSurface(controls[index], { .hovered = !disabled && (hovered == index || pressed_ == index), .selected = index == 4 && followLatest_, .focused = focused_ == index && popup_ < 0, .disabled = disabled });
        controlLabel(controls[index], labels[index], 18, disabled ? muted : ink);
    }
    panel(body.x, body.y, body.w, body.h, quietFill);
    auto* renderer = UIRenderer::getInstance();
    renderer->pushClip(viewport);
    const auto offset = scroll_.offset();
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
    drawUiScrollbars(scroll_);
    if (model_.omittedEntries > 0)
    {
        label(std::format("另有 {} 筆較早記錄未保留", model_.omittedEntries), 16, 488, 646, muted, 496);
    }
    if (popup_ >= 0)
    {
        const auto popup = popupFrame();
        panel(popup.x, popup.y, popup.w, popup.h, modalFill);
        for (int row = 0; row < std::min(8, int(options_.size()) - popupFirst_); ++row)
        {
            const SDL_Rect option{ popup.x, popup.y + row * popupRowHeight, popup.w, popupRowHeight };
            controlSurface(option, { .hovered = hovered == 100 + popupFirst_ + row, .selected = popupFirst_ + row == popupSelection_ });
            controlLabel(option, options_[popupFirst_ + row].second, 18, ink);
        }
    }
}

int BattleLogView::hit(SDL_FPoint point) const
{
    if (popup_ >= 0)
    {
        const auto popup = popupFrame();
        return contains(popup, point) ? 100 + popupFirst_ + int(point.y - popup.y) / popupRowHeight : -1;
    }
    for (int i = 0; i < controls.size(); ++i)
    {
        if ((model_.live || (i != 4 && i != 5)) && contains(controls[i], point))
        {
            return i;
        }
    }
    return -1;
}

void BattleLogView::onEvent(EngineEvent& event)
{
    int direction{ };
    if (event.type == EVENT_KEY_DOWN)
    {
        if (event.key.key == K_UP || event.key.key == K_LEFT)
        {
            direction = -1;
        }
        if (event.key.key == K_DOWN || event.key.key == K_RIGHT)
        {
            direction = 1;
        }
        if (event.key.key == SDLK_PAGEUP)
        {
            scroll_.scrollBy({ 0, -float(body.h) });
            followLatest_ = false;
        }
        if (event.key.key == SDLK_PAGEDOWN)
        {
            scroll_.scrollBy({ 0, float(body.h) });
            followLatest_ = false;
        }
    }
    if (event.type == EVENT_GAMEPAD_BUTTON_DOWN)
    {
        if (event.gbutton.button == GAMEPAD_BUTTON_DPAD_UP || event.gbutton.button == GAMEPAD_BUTTON_DPAD_LEFT)
        {
            direction = -1;
        }
        if (event.gbutton.button == GAMEPAD_BUTTON_DPAD_DOWN || event.gbutton.button == GAMEPAD_BUTTON_DPAD_RIGHT)
        {
            direction = 1;
        }
    }
    if (!direction)
    {
        return;
    }
    if (popup_ >= 0)
    {
        popupSelection_ = std::clamp(popupSelection_ + direction, 0, int(options_.size()) - 1);
        popupFirst_ = std::clamp(popupFirst_, std::max(0, popupSelection_ - 7), popupSelection_);
    }
    else
    {
        do
        {
            focused_ = (focused_ + direction + int(controls.size())) % int(controls.size());
        } while (!model_.live && (focused_ == 4 || focused_ == 5));
    }
}

bool BattleLogView::onConfirm()
{
    if (popup_ >= 0)
    {
        selectFilter(popupSelection_);
    }
    else
    {
        activate(focused_);
    }
    return true;
}
bool BattleLogView::onCancel()
{
    if (popup_ >= 0)
    {
        popup_ = -1;
        ++revision_;
    }
    else
    {
        commands_.publish(BattleLogCommand::Close);
    }

    return true;
}
void BattleLogView::onPointerInputReset()
{
    pressed_ = -1;
    scroll_.cancelDrag();
    popupDragStart_.reset();
    popupDragged_ = false;
}

Widget::PointerResult BattleLogView::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        onPointerInputReset();
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::Wheel)
    {
        if (popup_ >= 0)
        {
            popupFirst_ = std::clamp(popupFirst_ - int(event.wheel.y), 0, std::max(0, int(options_.size()) - 8));
        }
        else
        {
            scroll_.scrollBy({ -event.wheel.x * 36, -event.wheel.y * 36 });
            followLatest_ = false;
        }
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
    {
        pressed_ = hit(event.uiPosition);
        if (popup_ >= 0 && contains(popupFrame(), event.uiPosition))
        {
            popupDragStart_ = event.uiPosition;
            popupDragFirst_ = popupFirst_;
            popupDragged_ = false;
        }
        if (popup_ < 0)
        {
            if (scroll_.beginScrollbarDrag(event.uiPosition))
            {
                followLatest_ = false;
            }
            else if (scroll_.contains(event.uiPosition))
            {
                scroll_.beginDrag(event.uiPosition);
            }
        }
        return PointerResult::Captured;
    }
    if (event.phase == PointerPhase::Motion && popupDragStart_)
    {
        const float delta = popupDragStart_->y - event.uiPosition.y;
        if (std::abs(delta) >= 8)
        {
            popupDragged_ = true;
        }
        if (popupDragged_)
        {
            popupFirst_ = std::clamp(popupDragFirst_ + int(delta / popupRowHeight), 0, std::max(0, int(options_.size()) - 8));
        }
    }
    else if (event.phase == PointerPhase::Motion && scroll_.drag(event.uiPosition))
    {
        followLatest_ = false;
    }
    if (event.phase == PointerPhase::ButtonUp && event.button == SDL_BUTTON_LEFT)
    {
        const int target = hit(event.uiPosition);
        const int pressed = pressed_;
        const bool dragged = popupDragged_;
        onPointerInputReset();
        if (dragged)
        {
            return PointerResult::Handled;
        }
        if (popup_ >= 0)
        {
            if (target >= 100 && target == pressed)
            {
                selectFilter(target - 100);
            }
            else
            {
                popup_ = -1;
                ++revision_;
            }
        }
        else if (target >= 0 && target == pressed)
        {
            focused_ = target;
            activate(target);
        }
    }
    return PointerResult::Handled;
}
