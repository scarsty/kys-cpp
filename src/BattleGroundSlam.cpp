#include "BattleGroundSlam.h"

#include <algorithm>
#include <cmath>
#include <numbers>

void BattleGroundSlam::clear()
{
    waves_.clear();
}

void BattleGroundSlam::advance()
{
    for (auto& wave : waves_) ++wave.ageFrames;
    std::erase_if(waves_, [](const auto& wave) { return wave.ageFrames >= BattleGroundSlamDurationFrames; });
}

void BattleGroundSlam::addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position)
{
    using KysChess::Battle::BattleVisualEventType;
    if (event.type != BattleVisualEventType::ProjectileHit || !event.meleeContact
        || event.visualEffectId < 0) return;
    // 同一接觸範圍命中多人仍共用地面衝擊，不在每名受擊者腳下疊加一圈。
    for (const auto& wave : waves_)
        if (wave.attackId == event.effectId
            || (wave.sourceUnitId == event.sourceUnitId && wave.ageFrames <= 2
                && std::hypot(wave.position.x - position.x, wave.position.y - position.y) <= 48.0f)) return;

    BattleGroundSlamWave wave;
    wave.position = {position.x, position.y, 2};
    wave.attackId = event.effectId;
    wave.sourceUnitId = event.sourceUnitId;
    wave.targetUnitId = event.targetUnitId;
    wave.ultimate = event.ultimateCast;
    wave.radius = std::max(event.meleeSplashRadius, event.ultimateCast ? 140.0f : 76.0f);
    const auto profile = battleWugongVfxProfile(event.visualEffectId);
    wave.color = profile ? profile->color : KysChess::Battle::BattlePresentationColor{200, 215, 225, 255};
    constexpr size_t MaxWaves = 8;
    if (waves_.size() == MaxWaves) waves_.erase(waves_.begin());
    waves_.push_back(wave);
}

BattleVfxGeometry BattleGroundSlam::geometry(const BattleGroundSlamWave& wave)
{
    using namespace BattleVfxShapes;
    constexpr float Tau = 2 * std::numbers::pi_v<float>;
    const float t = std::clamp(float(wave.ageFrames) / BattleGroundSlamDurationFrames, 0.0f, 1.0f);
    const float remaining = 1 - t;
    const float expansion = 1 - remaining * remaining * remaining;
    const float radius = 12 + (wave.radius - 12) * expansion;
    const float fade = remaining * remaining;
    const KysChess::Battle::BattlePresentationColor tint{static_cast<uint8_t>((235 * 3 + wave.color.r) / 4),
        static_cast<uint8_t>((240 * 3 + wave.color.g) / 4), static_cast<uint8_t>((245 * 3 + wave.color.b) / 4), 255};
    BattleVfxGeometry out;
    out.reserve(240);
    // 中心不填色；薄前緣與稀疏次弧沿地面擴散，保留棋子及地形可讀性。
    for (int sector = 0; sector < 3; ++sector)
    {
        const float start = sector * Tau / 3 + .12f;
        arc(out, wave.position, radius, radius, start, 1.85f, tint, 1.5f + 1.6f * remaining, .6f * fade);
        arc(out, wave.position + Pointf{0, 0, 1}, radius * .82f, radius * .82f,
            start + .24f, 1.15f, tint, 4.5f * remaining, .14f * fade);
    }
    // 接觸瞬間先壓下一個短環，再交給向外的氣浪，讓動作有落地重量。
    const float contact = std::max(0.0f, 1 - wave.ageFrames / 5.0f);
    arc(out, wave.position, 8 + 22 * contact, 8 + 22 * contact, .2f, Tau - .4f,
        tint, 2.4f, .45f * contact);

    // 風絲只離地少許，沿衝擊外緣掠起；不使用大片實心煙霧或持續裂地貼圖。
    for (int wisp = 0; wisp < 7; ++wisp)
    {
        const float start = wisp * Tau / 7 + .17f;
        for (int segment = 0; segment < 6; ++segment)
        {
            const auto point = [&](float u) {
                const float angle = start + u * .23f;
                const float distance = radius * (.94f + u * .16f);
                return wave.position + Pointf{std::cos(angle) * distance, std::sin(angle) * distance,
                    std::sin(u * std::numbers::pi_v<float>) * (6 + 12 * expansion)};
            };
            const float a = segment / 6.0f, b = (segment + 1) / 6.0f;
            line(out, point(a), point(b), tint, 1.2f,
                .28f * fade * std::sin((a + b) * .5f * std::numbers::pi_v<float>));
        }
    }
    // 接觸後從地面掀起短促氣刃，保留上方原本的招式定點貼圖。
    const float rise = std::sin(std::min(1.0f, t * 2) * std::numbers::pi_v<float>);
    for (int blade = 0; blade < 4; ++blade)
    {
        const float angle = blade * Tau / 4 + .38f;
        const Pointf foot = wave.position + Pointf{std::cos(angle) * 20, std::sin(angle) * 20};
        const float height = (wave.ultimate ? 70.0f : 48.0f) * rise;
        const Pointf tip = foot + Pointf{std::cos(angle) * 14, std::sin(angle) * 14, height};
        line(out, foot, tip, wave.color, 2.2f, .62f * fade * rise);
        line(out, tip, tip + Pointf{std::cos(angle) * 11, std::sin(angle) * 11, -height * .42f},
            tint, 1.3f, .55f * fade * rise);
    }
    return out;
}
