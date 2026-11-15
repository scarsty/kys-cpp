#include "BattleStatusVfx.h"
#include "ChessBattleEffectSemantics.h"
#include "battle/BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>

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

void BattleStatusVfx::pulse(Unit& unit, Cue cue, BattleStatusKind kind)
{
    if (std::ranges::any_of(unit.pulses, [&](const Pulse& p)
        { return p.start == frame_ && p.cue == cue && p.kind == kind; })) return;
    unit.pulses.push_back({cue, kind, frame_});
}

void BattleStatusVfx::synchronize(int frame, std::span<const BattleStatusVfxUnit> snapshots,
    std::span<const BattleLogEvent> events)
{
    if (frame == frame_) return;
    assert(frame > frame_);
    frame_ = frame;
    for (const auto& snapshot : snapshots)
    {
        const auto [it, inserted] = units_.try_emplace(snapshot.unitId);
        auto& unit = it->second;
        std::erase_if(unit.pulses, [&](const auto& p) { return frame_ - p.start >= PulseFrames; });
        if (!inserted && snapshot.alive)
        {
            for (size_t i = 0; i < snapshot.marks.size(); ++i)
            {
                const auto kind = static_cast<BattleStatusKind>(i);
                if (snapshot.marks[i] > 0 && unit.current.marks[i] == 0) pulse(unit, Cue::Applied, kind);
                if (snapshot.marks[i] == 0 && unit.current.marks[i] > 0) pulse(unit, Cue::Removed, kind);
            }
            if (snapshot.shield > unit.current.shield || snapshot.statusShield > unit.current.statusShield
                || snapshot.staggerShield > unit.current.staggerShield) pulse(unit, Cue::Guard);
            if (unit.current.shield > 0 && snapshot.shield == 0) pulse(unit, Cue::Break);
            // 抵擋、落空沿用既有命中呈現，不在每次消耗時疊加大型護罩。
        }
        unit.current = snapshot;
        if (!snapshot.alive) unit.pulses.clear();
    }
    for (const auto& event : events)
    {
        const auto it = units_.find(event.targetUnitId);
        if (it == units_.end() || !it->second.current.alive) continue;
        auto& unit = it->second;
        if (event.type == BattleLogEventType::Heal && event.amount > 0) pulse(unit, Cue::Heal);
        if (event.type == BattleLogEventType::Damage && event.amount > 0)
        {
            if (event.damageKind == BattleDamageKind::Poison) pulse(unit, Cue::Tick, BattleStatusKind::Poison);
            if (event.damageKind == BattleDamageKind::Bleed) pulse(unit, Cue::Tick, BattleStatusKind::Bleed);
        }
        if (event.statusId == BattleStatusSemanticId::StatusRemoved) pulse(unit, Cue::Cleanse);
        if (event.resourceId == BattleResourceSemanticId::MagicPoints && event.newAmount > event.previousAmount
            && event.statusId == BattleStatusSemanticId::ResourceChanged) pulse(unit, Cue::Mana);
    }
}

std::vector<BattleVfxSprite> BattleStatusVfx::sprites(int unitId) const
{
    std::vector<BattleVfxSprite> out;
    const auto it = units_.find(unitId);
    if (it == units_.end() || !it->second.current.alive) return out;
    const auto& unit = it->second;
    if (!unit.pulses.empty())
    {
        // 同時上多種狀態時只播一個最晚的短脈衝，避免棋子被特效覆蓋。
        const auto& pulse = unit.pulses.back();
        const int age = frame_ - pulse.start;
        int eftId{};
        switch (pulse.cue)
        {
        case Cue::Applied: eftId = 321; break;
        case Cue::Tick: eftId = 322; break;
        case Cue::Removed: eftId = 323; break;
        case Cue::Break: eftId = 324; break;
        case Cue::Heal: eftId = 325; break;
        case Cue::Mana: eftId = 326; break;
        case Cue::Cleanse: eftId = 327; break;
        case Cue::Guard: eftId = 328; break;
        }
        const float fade = (1 - age / float(PulseFrames));
        out.push_back({eftId, age, {0, -65}, .66f, .48f * fade});
    }
    return out;
}
