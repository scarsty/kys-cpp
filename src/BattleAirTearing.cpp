#include "BattleAirTearing.h"
#include "BattlePresentationEffects.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace
{
constexpr float AirTearingIntensity = 0.50f;
}

void BattleAirTearing::clear()
{
    waves_.clear();
}

void BattleAirTearing::advance()
{
    for (auto& wave : waves_) ++wave.ageFrames;
    std::erase_if(waves_, [](const auto& wave) { return wave.ageFrames >= wave.durationFrames; });
}

void BattleAirTearing::addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position)
{
    using KysChess::Battle::BattleVisualEventType;
    if (event.type != BattleVisualEventType::ProjectileHit || !event.ultimateCast || event.attackForm == KysChess::Battle::BattleAttackForm::Melee) return;
    const bool strong = event.impactSceneShake > 0;

    BattleAirTearingWave incoming;
    incoming.position = position;
    incoming.position.z += BattleQiHeight;
    incoming.targetUnitId = event.targetUnitId;
    incoming.durationFrames = strong ? 24 : 18;
    incoming.maxRadius = strong ? (event.through ? 100.0f : 160.0f) : (event.through ? 72.0f : 96.0f);
    incoming.strength = (strong ? (event.through ? 10.0f : 12.0f) : (event.through ? 7.5f : 9.0f))
        * AirTearingIntensity;
    if (event.visualEffectId == KysChess::EFT_TIGER_BLADE)
    {
        incoming.maxRadius *= .60f;
        incoming.strength *= .50f;
    }

    // 同一輪齊射在身旁連續接觸時共用一個波紋，不疊加成全畫面抖動。
    for (auto& wave : waves_)
    {
        if (wave.ageFrames <= 2 && (wave.position - incoming.position).norm() <= 24.0f)
        {
            wave.durationFrames = std::max(wave.durationFrames, incoming.durationFrames);
            wave.maxRadius = std::max(wave.maxRadius, incoming.maxRadius);
            wave.strength = std::max(wave.strength, incoming.strength);
            return;
        }
    }
    constexpr size_t MaxWaves = 8;
    if (waves_.size() == MaxWaves) waves_.erase(waves_.begin());
    waves_.push_back(incoming);
}

BattleAirTearingRing BattleAirTearing::project(
    const BattleAirTearingWave& wave, Pointf center, float worldToScreenScale)
{
    assert(wave.durationFrames > 0);
    assert(worldToScreenScale > 0.0f);
    const float progress = std::clamp(float(wave.ageFrames) / wave.durationFrames, 0.0f, 1.0f);
    const float remaining = 1.0f - progress;
    const float radius = wave.maxRadius * (1.0f - remaining * remaining);
    const float onset = std::min(1.0f, wave.ageFrames / 2.0f);
    return {center, radius * worldToScreenScale, (14.0f + radius * 0.14f) * worldToScreenScale,
        wave.strength * worldToScreenScale * onset * std::pow(remaining, 1.5f)};
}

Pointf BattleAirTearing::sourceSample(
    Pointf destination, Pointf canvas, std::span<const BattleAirTearingRing> rings)
{
    assert(canvas.x > 0.0f && canvas.y > 0.0f);
    Pointf displacement;
    for (const auto& ring : rings)
    {
        const Pointf offset = destination - ring.center;
        const float distance = std::hypot(offset.x, offset.y);
        if (distance == 0.0f || ring.strength == 0.0f) continue;
        assert(ring.width > 0.0f);
        const float bandDistance = (distance - ring.radius) / ring.width;
        if (std::abs(bandDistance) > 3.0f) continue;
    const float amplitude = ring.strength * (1.0f - 2.0f * bandDistance)
        * std::exp(-2.0f * bandDistance * bandDistance);
        displacement += offset * (amplitude / distance);
    }
    constexpr float MaxDisplacement = 10.0f * AirTearingIntensity;
    const float magnitude = displacement.norm();
    if (magnitude > MaxDisplacement) displacement *= MaxDisplacement / magnitude;
    // 邊界固定，避免取樣移出場景而產生黑邊或拉伸。
    const float edgeDistance = std::min({destination.x, destination.y,
        canvas.x - destination.x, canvas.y - destination.y});
    displacement *= std::clamp(edgeDistance / 24.0f, 0.0f, 1.0f);
    const auto source = destination + displacement;
    return {std::clamp(source.x, 0.0f, canvas.x), std::clamp(source.y, 0.0f, canvas.y)};
}
