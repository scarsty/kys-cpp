#include "BattleStatusVfx.h"
#include "ChessBattleEffectSemantics.h"
#include "ChessEftIds.h"
#include "battle/BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <utility>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{
constexpr int PulseFrames = 24;
}

BattleStatusVfxUnit snapshotBattleStatusVfx(const BattleRuntimeUnitRecord& record)
{
    BattleStatusVfxUnit result;
    result.unitId = record.core.id;
    result.alive = record.core.alive;
    result.shield = record.core.shield;
    result.statusShield = record.status.effects.statusShield;
    result.staggerShield = record.status.effects.staggerShield;
    for (const auto& status : record.status.effects.statuses)
    {
        if (status.kind == BattleStatusKind::NextAttackCritical) continue;
        const auto quantity = statusCatalogEntry(status.kind).quantity;
        auto& count = result.marks[static_cast<size_t>(status.kind)];
        if (quantity == StatusQuantityModel::None) count = 1;
        else count += status.stacks;
    }
    return result;
}

void BattleStatusVfx::clear()
{
    units_.clear();
    frame_ = -1;
}

void BattleStatusVfx::advanceTo(int frame)
{
    assert(frame >= frame_);
    frame_ = frame;
    for (auto& [id, unit] : units_)
        for (auto& active : unit.pulses)
            if (active && frame_ - active->start >= PulseFrames) active.reset();
}

BattleStatusVfx::Appearance BattleStatusVfx::appearance(Cue cue)
{
    switch (cue)
    {
    case Cue::Applied: return {321, {0, -40}, 1.0f, 0, 1};
    case Cue::Tick: return {322, {0, -40}, .85f, 0, 2};
    case Cue::Removed: return {323, {0, -40}, .85f, 0, 0};
    case Cue::Break: return {324, {0, -40}, 1.1f, 0, 4};
    case Cue::Guard: return {328, {0, -40}, 1.15f, 1, 3};
    case Cue::Heal: return {EFT_HEAL, {}, 1.0f, 3, 1};
    case Cue::Cleanse: return {EFT_CUE_CLEANSE, {0, -40}, 1.15f, 1, 6};
    case Cue::Mana: return {326, {0, -36}, .95f, 2, 1};
    case Cue::Positive: return {EFT_CUE_POSITIVE, {}, 1.15f, 1, 1};
    case Cue::Sword: return {EFT_CUE_SWORD, {}, 1.15f, 1, 4};
    case Cue::Guardian: return {EFT_CUE_GUARDIAN, {0, -40}, 1.2f, 1, 5};
    case Cue::Fire: return {EFT_CUE_FIRE, {0, -40}, 1.2f, 1, 2};
    }
    std::unreachable();
}

std::optional<BattleStatusVfx::Cue> BattleStatusVfx::roleEffectCue(const BattleVisualEvent& event)
{
    if (event.type != BattleVisualEventType::RoleEffect) return {};
    switch (event.effectId)
    {
    case EFT_HEAL: return Cue::Heal;
    case EFT_CUE_POSITIVE: return Cue::Positive;
    case EFT_CUE_CLEANSE: return Cue::Cleanse;
    case EFT_CUE_SWORD: return Cue::Sword;
    case EFT_CUE_GUARDIAN: return Cue::Guardian;
    case EFT_CUE_FIRE: return Cue::Fire;
    default: return {};
    }
}

bool BattleStatusVfx::handlesRoleEffect(const BattleVisualEvent& event)
{
    return roleEffectCue(event).has_value();
}

void BattleStatusVfx::pulse(Unit& unit, Cue cue)
{
    const auto style = appearance(cue);
    auto& active = unit.pulses[style.channel];
    // 同類在一次完整動畫內合併，不從第一幀反覆重播；高優先提示可替換低優先提示。
    if (active && appearance(active->cue).priority >= style.priority) return;
    active = Pulse{cue, frame_};
}

void BattleStatusVfx::synchronize(int frame, std::span<const BattleStatusVfxUnit> snapshots,
    std::span<const BattleLogEvent> events, std::span<const BattleVisualEvent> visualEvents)
{
    if (frame == frame_) return;
    assert(frame > frame_);
    advanceTo(frame);
    for (const auto& snapshot : snapshots)
    {
        const auto [it, inserted] = units_.try_emplace(snapshot.unitId);
        auto& unit = it->second;
        if (!inserted && snapshot.alive)
        {
            for (size_t i = 0; i < snapshot.marks.size(); ++i)
            {
                const auto kind = static_cast<BattleStatusKind>(i);
                if (snapshot.marks[i] > unit.current.marks[i])
                    pulse(unit, statusCatalogEntry(kind).negative ? Cue::Applied
                        : kind == BattleStatusKind::SwordGuard ? Cue::Sword : Cue::Positive);
                if (snapshot.marks[i] == 0 && unit.current.marks[i] > 0
                    && statusCatalogEntry(kind).negative) pulse(unit, Cue::Removed);
            }
            if (snapshot.shield > unit.current.shield || snapshot.statusShield > unit.current.statusShield
                || snapshot.staggerShield > unit.current.staggerShield) pulse(unit, Cue::Guard);
            if (unit.current.shield > 0 && snapshot.shield == 0) pulse(unit, Cue::Break);
            // 抵擋、落空沿用既有命中呈現，不在每次消耗時疊加大型護罩。
        }
        unit.current = snapshot;
        if (!snapshot.alive) unit.pulses = {};
    }
    for (const auto& event : events)
    {
        const auto it = units_.find(event.targetUnitId);
        if (it == units_.end() || !it->second.current.alive) continue;
        auto& unit = it->second;
        if (event.type == BattleLogEventType::Heal && event.amount > 0)
            pulse(unit, event.resourceId == BattleResourceSemanticId::MagicPoints ? Cue::Mana : Cue::Heal);
        if (event.type == BattleLogEventType::Damage && event.amount > 0)
        {
            if (event.damageKind == BattleDamageKind::Poison || event.damageKind == BattleDamageKind::Bleed)
                pulse(unit, Cue::Tick);
        }
        if (event.statusId == BattleStatusSemanticId::StatusRemoved) pulse(unit, Cue::Cleanse);
        if (event.resourceId == BattleResourceSemanticId::MagicPoints && event.newAmount > event.previousAmount
            && event.statusId == BattleStatusSemanticId::ResourceChanged) pulse(unit, Cue::Mana);
    }
    // 正式角色特效與結算記錄共用同一播放佇列，避免雙層提示互相抑制或重複播放。
    for (const auto& event : visualEvents)
    {
        const auto cue = roleEffectCue(event);
        if (!cue) continue;
        const auto it = units_.find(event.targetUnitId);
        assert(it != units_.end());
        if (it->second.current.alive) pulse(it->second, *cue);
    }
}

std::vector<BattleVfxSprite> BattleStatusVfx::sprites(int unitId) const
{
    std::vector<BattleVfxSprite> out;
    const auto it = units_.find(unitId);
    if (it == units_.end() || !it->second.current.alive) return out;
    const auto& unit = it->second;
    for (const auto& active : unit.pulses)
    {
        if (!active) continue;
        const int age = frame_ - active->start;
        const auto style = appearance(active->cue);
        // 主體維持完整亮度，只在末四幀收尾；錨點放在身體範圍，不再懸在頭頂。
        const float fade = std::min(1.0f, (PulseFrames - age) / 4.0f);
        out.push_back({style.eftId, age, style.offset, style.scale, fade, PulseFrames});
    }
    return out;
}
