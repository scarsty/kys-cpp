#include "BattleStatusVfx.h"
#include "ChessBattleEffectSemantics.h"
#include "ChessEftIds.h"
#include "battle/BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <utility>

using namespace KysChess;
using namespace KysChess::Battle;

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
            if (active && frame_ - active->start >= appearance(active->cue).durationFrames) active.reset();
}

BattleStatusVfx::Appearance BattleStatusVfx::appearance(Cue cue)
{
    switch (cue)
    {
    case Cue::Applied: return {BattleCommonVfx::StatusApplied, {0, -36}, .78f, 0, 3, 12, 18};
    case Cue::Tick: return {BattleCommonVfx::StatusTick, {0, -36}, .60f, 0, 1, 8, 24};
    case Cue::Removed: return {BattleCommonVfx::StatusRemoved, {0, -36}, .70f, 0, 0, 10, 12};
    case Cue::Break: return {BattleCommonVfx::StatusBreak, {0, -36}, .90f, 0, 5, 12, 8};
    case Cue::Guard: return {BattleCommonVfx::StatusGuard, {0, -36}, .90f, 1, 4, 14, 12};
    case Cue::Heal: return {BattleCommonVfx::CueHeal, {0, -24}, 0.95f, 3, 1, 22, 4};
    case Cue::Cleanse: return {BattleCommonVfx::CueCleanse, {0, -36}, 1.0f, 1, 7, 16, 8};
    case Cue::Mana: return {BattleCommonVfx::StatusMana, {0, -32}, .72f, 2, 1, 10, 24};
    case Cue::Positive: return {BattleCommonVfx::CuePositive, {}, .85f, 1, 1, 12, 30};
    case Cue::Sword: return {BattleCommonVfx::CueSword, {}, .90f, 1, 4, 14, 18};
    case Cue::Guardian: return {BattleCommonVfx::CueGuardian, {0, -36}, 1.0f, 1, 6, 16, 12};
    case Cue::Fire: return {BattleCommonVfx::CueFire, {0, -36}, .90f, 1, 2, 12, 24};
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
    auto& nextAllowed = unit.nextAllowedFrames[static_cast<size_t>(cue)];
    if (frame_ < nextAllowed) return;
    // Merge same-category cues within one full animation instead of restarting at frame zero; higher-priority cues replace lower ones.
    if (active && appearance(active->cue).priority >= style.priority) return;
    active = Pulse{cue, frame_};
    nextAllowed = frame_ + style.durationFrames + style.repeatDelayFrames;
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
            // Blocks and misses reuse existing hit presentation rather than stacking a large barrier on every charge spent.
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
    // Unit VFX events and resolution logs share one playback queue so dual cues never suppress or duplicate each other.
    for (const auto& event : visualEvents)
    {
        const auto cue = roleEffectCue(event);
        if (!cue) continue;
        const auto it = units_.find(event.targetUnitId);
        assert(it != units_.end());
        if (it->second.current.alive) pulse(it->second, *cue);
    }
}

std::pmr::vector<BattleVfxSprite> BattleStatusVfx::sprites(int unitId, std::pmr::memory_resource* memory) const
{
    std::pmr::vector<BattleVfxSprite> out(memory);
    const auto it = units_.find(unitId);
    if (it == units_.end() || !it->second.current.alive) return out;
    const auto& unit = it->second;
    const Pulse* primary{};
    for (size_t channel = 0; channel < 3; ++channel)
        if (const auto& active = unit.pulses[channel]; active
            && (!primary || appearance(active->cue).priority > appearance(primary->cue).priority))
            primary = &*active;
    for (const auto* active : {primary, unit.pulses[3] ? &*unit.pulses[3] : nullptr})
    {
        if (!active) continue;
        const int age = frame_ - active->start;
        const auto style = appearance(active->cue);
        // Hold full brightness until the final four frames; anchor over the unit body rather than floating above the head.
        Pointf offset = style.offset;
        float fade = std::min(1.0f, (style.durationFrames - age) / 4.0f);
        if (active->cue == Cue::Heal)
        {
            // Rise gently from feet upward through the character's torso without double-fading the baked tail.
            const float progress = static_cast<float>(age) / static_cast<float>(std::max(1, style.durationFrames));
            offset.y -= progress * 14.0f;
            fade = std::min(1.0f, (style.durationFrames - age) / 3.0f);
        }
        out.push_back({style.clip, age, offset, style.scale, fade, style.durationFrames});
    }
    return out;
}
