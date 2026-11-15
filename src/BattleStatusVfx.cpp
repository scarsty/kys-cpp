#include "BattleStatusVfx.h"
#include "ChessBattleEffectSemantics.h"
#include "battle/BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{
constexpr float Tau = std::numbers::pi_v<float> * 2;
constexpr int PulseFrames = 24;

BattlePresentationColor statusColor(BattleStatusKind kind)
{
    switch (kind)
    {
    case BattleStatusKind::Poison: case BattleStatusKind::Huagong: return {157, 224, 139, 255};
    case BattleStatusKind::Bleed: return {245, 133, 122, 255};
    case BattleStatusKind::ColdPoison: return {166, 233, 255, 255};
    case BattleStatusKind::Stun: return {255, 223, 133, 255};
    case BattleStatusKind::MpBlocked: return {204, 179, 250, 255};
    default: return statusCatalogEntry(kind).negative ? BattlePresentationColor{227, 169, 202, 255}
        : BattlePresentationColor{177, 226, 248, 255};
    }
}

void markGlyph(BattleVfxGeometry& out, BattleStatusKind kind, Pointf p, int quantity, int frame)
{
    using namespace BattleVfxShapes;
    const auto color = statusColor(kind);
    // 簡潔標記與檢視器共用狀態語意；小圖不塞入文字或虛構倒數。
    switch (kind)
    {
    case BattleStatusKind::Stun:
        for (int i = 0; i < 3; ++i)
        {
            const float a = frame * .07f + i * Tau / 3;
            spark(out, p + Pointf{std::cos(a) * 7, std::sin(a) * 3}, 2, color);
        }
        break;
    case BattleStatusKind::MpBlocked:
        arc(out, p + Pointf{0, -2}, 4, 5, std::numbers::pi_v<float>, std::numbers::pi_v<float>, color, 1.6f);
        line(out, p + Pointf{-5, 0}, p + Pointf{5, 0}, color, 2);
        line(out, p + Pointf{0, 0}, p + Pointf{0, 5}, color, 4);
        break;
    case BattleStatusKind::Bleed:
    case BattleStatusKind::Poison:
        line(out, p + Pointf{0, -6}, p + Pointf{-4, 3}, color, 1.8f);
        line(out, p + Pointf{-4, 3}, p + Pointf{4, 3}, color, 2.4f);
        line(out, p + Pointf{4, 3}, p + Pointf{0, -6}, color, 1.8f);
        if (kind == BattleStatusKind::Poison) spark(out, p, 1.8f, color);
        break;
    case BattleStatusKind::ColdPoison:
        for (int i = 0; i < 3; ++i)
        {
            const Pointf ray{std::cos(i * Tau / 6) * 6, std::sin(i * Tau / 6) * 6};
            line(out, p - ray, p + ray, color, 1.4f);
        }
        break;
    default:
        arc(out, p, 5.5f, 5.5f, 0, Tau, color, 1.5f);
        line(out, p + Pointf{-3, 3}, p + Pointf{3, -3}, color, 1.5f);
        break;
    }
    // 次數及層數只加最多五個刻點，完整數字留在既有檢視器。
    for (int i = 0; i < std::min(quantity, 5); ++i)
        line(out, p + Pointf{-5 + i * 2.5f, 9}, p + Pointf{-4 + i * 2.5f, 9}, color, 1.5f);
}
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
                if ((kind == BattleStatusKind::DamageBlockLayer || kind == BattleStatusKind::SingleHitCapLayer
                    || kind == BattleStatusKind::SwordGuard) && snapshot.marks[i] < unit.current.marks[i])
                    pulse(unit, Cue::Guard, kind);
            }
            if (snapshot.shield > unit.current.shield || snapshot.statusShield > unit.current.statusShield
                || snapshot.staggerShield > unit.current.staggerShield) pulse(unit, Cue::Guard);
            if (unit.current.shield > 0 && snapshot.shield == 0) pulse(unit, Cue::Break);
            else if (snapshot.shield < unit.current.shield || snapshot.statusShield < unit.current.statusShield
                || snapshot.staggerShield < unit.current.staggerShield) pulse(unit, Cue::Guard);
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

BattleVfxGeometry BattleStatusVfx::geometry(int unitId) const
{
    using namespace BattleVfxShapes;
    BattleVfxGeometry out;
    const auto it = units_.find(unitId);
    if (it == units_.end() || !it->second.current.alive) return out;
    const auto& unit = it->second;
    int markIndex{};
    for (size_t i = 0; i < unit.current.marks.size(); ++i)
    {
        const int count = unit.current.marks[i];
        if (count == 0) continue;
        const auto kind = static_cast<BattleStatusKind>(i);
        const int column = markIndex % 5, row = markIndex / 5;
        markGlyph(out, kind, {-32 + column * 16.0f, -145 - row * 20.0f}, count, frame_);
        ++markIndex;
        if (kind == BattleStatusKind::Poison || kind == BattleStatusKind::Bleed || kind == BattleStatusKind::ColdPoison)
            for (int n = 0; n < 3; ++n)
            {
                const float t = float((frame_ + n * 17) % 60) / 60;
                const bool blood = kind == BattleStatusKind::Bleed;
                const Pointf p{-18 + n * 18.0f + std::sin(t * Tau) * 4, -35 - (blood ? 1 - t : t) * 45};
                line(out, p, p + Pointf{blood ? 0.5f : 2, blood ? 5.0f : -3.0f}, statusColor(kind), 2, std::sin(t * std::numbers::pi_v<float>) * .5f);
            }
    }
    const BattlePresentationColor guard{177, 226, 248, 255};
    if (unit.current.shield > 0) arc(out, {0, -54}, 29, 44, -.95f, 1.9f, guard, 1.5f, .4f);
    if (unit.current.statusShield > 0) arc(out, {0, -54}, 34, 48, 2.2f, 1.9f, {213, 186, 250, 255}, 1.5f, .4f);
    if (unit.current.staggerShield > 0) arc(out, {0, -54}, 25, 39, .5f, 2.1f, {244, 215, 159, 255}, 1.5f, .4f);
    for (const auto& p : unit.pulses)
    {
        const float t = float(frame_ - p.start) / PulseFrames;
        const float fade = (1 - t) * (1 - t);
        auto color = statusColor(p.kind);
        if (p.cue == Cue::Heal || p.cue == Cue::Cleanse) color = {178, 250, 213, 255};
        if (p.cue == Cue::Guard || p.cue == Cue::Break) color = guard;
        if (p.cue == Cue::Mana) color = {155, 208, 255, 255};
        const Pointf chest{0, -70};
        if (p.cue == Cue::Heal || p.cue == Cue::Mana)
        {
            for (int i = 0; i < 4; ++i)
            {
                const Pointf at{(i - 1.5f) * 14, -35 - t * 55 - (i % 2) * 12};
                spark(out, at, p.cue == Cue::Heal ? 4 : 2.5f, color, fade);
            }
        }
        else if (p.cue == Cue::Break || p.cue == Cue::Cleanse || p.cue == Cue::Removed)
        {
            for (int i = 0; i < 8; ++i)
            {
                const float a = i * Tau / 8;
                const Pointf v{std::cos(a), std::sin(a)};
                line(out, chest + v * (20 + t * 20), chest + v * (25 + t * 32), color, 2, fade * .7f);
            }
        }
        else
        {
            arc(out, chest, 16 + t * 18, 24 + t * 22, -.9f, 1.8f, color, 3, fade);
            arc(out, chest, 16 + t * 18, 24 + t * 22, 2.2f, 1.8f, color, 2, fade * .7f);
        }
    }
    return out;
}
