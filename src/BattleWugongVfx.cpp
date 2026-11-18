#include "BattleWugongVfx.h"
#include "ChessEftIds.h"
#include "ChessGameContent.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <numbers>

using KysChess::Battle::BattlePresentationColor;

BattleVfxGeometry battleConductionGeometry(BattleVfxFamily family, Pointf from, Pointf to, int frame, int seed,
    BattlePresentationColor color, float alpha)
{
    BattleVfxGeometry strokes;
    const auto direction = to - from;
    auto side = Pointf{-direction.y, direction.x};
    side.normXYTo(1);
    const int count = std::clamp(int(direction.norm() / 24), 3, 20);
    auto previous = from;
    for (int i = 1; i <= count; ++i)
    {
        const float t = float(i) / count;
        const auto hash = static_cast<std::uint32_t>(seed * 97 + i * 101 + frame / 2 * 53);
        const float jitter = (int((hash * 2654435761u) >> 26) - 32) / 32.0f;
        const float envelope = std::sin(t * std::numbers::pi_v<float>);
        const float bend = i == count ? 0
            : family == BattleVfxFamily::JadeFluteChain ? envelope * std::sin(t * 8 + frame * .16f) * 7
            : family == BattleVfxFamily::PhantomYinChain ? jitter * 1.5f
            : family == BattleVfxFamily::SevenStarChain ? jitter * 3 : jitter * 6;
        const auto next = from + direction * t + side * bend;
        BattleVfxShapes::line(strokes, previous, next, color, 3.5f, alpha * .14f);
        BattleVfxShapes::line(strokes, previous, next, color, 1.3f, alpha * .85f);
        BattleVfxShapes::line(strokes, previous, next, {230, 242, 255, 255}, .65f, alpha * .7f);
        previous = next;
    }
    return strokes;
}

namespace BattleVfxShapes
{
void line(BattleVfxGeometry& out, Pointf from, Pointf to, BattlePresentationColor color, float width, float alpha)
{
    color.a = static_cast<uint8_t>(color.a * std::clamp(alpha, 0.0f, 1.0f));
    out.push_back({from, to, color, width});
}

void arc(BattleVfxGeometry& out, Pointf center, float radiusX, float radiusY,
    float start, float sweep, BattlePresentationColor color, float width, float alpha)
{
    constexpr int Segments = 28;
    for (int i = 0; i < Segments; ++i)
    {
        const float a = start + sweep * i / Segments;
        const float b = start + sweep * (i + 1) / Segments;
        line(out, center + Pointf{std::cos(a) * radiusX, std::sin(a) * radiusY},
            center + Pointf{std::cos(b) * radiusX, std::sin(b) * radiusY}, color, width,
            alpha * (0.25f + 0.75f * std::sin((i + 0.5f) / Segments * std::numbers::pi_v<float>)));
    }
}

}

BattleVfxSpriteAppearance battleVfxSpriteAppearance(int eftId)
{
    using namespace KysChess;
    switch (eftId)
    {
    case EFT_QI_PROJECTILE: return {{.65f, 1.5f}, .95f};
    case EFT_MERIDIAN_PROJECTILE: return {{.54f, .48f}, 1};
    case EFT_PALM_PROJECTILE: return {{.62f, .46f}, 1};
    case EFT_QI_CAST: return {{.8f, .8f}, .9f};
    case EFT_MERIDIAN_CAST: return {{.68f, .68f}, .85f};
    case EFT_PALM_CAST: return {{.55f, .55f}, .8f};
    case EFT_QI_IMPACT: return {{.82f, .82f}, 1};
    case EFT_MERIDIAN_IMPACT: return {{.72f, .72f}, 1};
    }
    if (const auto resolved = battleVfxFamilyForEft(eftId))
    {
        const auto family = *resolved;
        const int phase = eftId - battleWugongEftId(family, BattleVfxPhase::Cast);
        // 命中短擊有獨立的完整輪廓，不套用飛行彈體的縮薄及低透明度。
        if (phase == static_cast<int>(BattleVfxPhase::Impact))
            return family == BattleVfxFamily::Blade ? BattleVfxSpriteAppearance{{.60f, .60f}, 1}
                : family == BattleVfxFamily::SevenStar ? BattleVfxSpriteAppearance{{.70f, .70f}, .92f}
                : BattleVfxSpriteAppearance{{.74f, .74f}, 1};
        if (phase == static_cast<int>(BattleVfxPhase::Cast)) return {{.62f, .62f}, .90f};
        if (family == BattleVfxFamily::SevenStar)
            return phase == static_cast<int>(BattleVfxPhase::Flight)
                ? BattleVfxSpriteAppearance{{.82f, .70f}, .92f}
                : BattleVfxSpriteAppearance{{.75f, .75f}, .90f};
        if (family == BattleVfxFamily::Blade) return {{.70f, .82f}, .82f};
        if (family == BattleVfxFamily::BloodBlade) return {{.64f, .78f}, .88f};
        if (family == BattleVfxFamily::DuguNineSwords) return {{.56f, .78f}, .94f};
        // 劍弧保留曲線輪廓，避免沿用細長彈體的橫截面壓縮。
        if (battleWugongUsesSlash(family)) return {{.54f, .74f}, .86f};
        if (phase == static_cast<int>(BattleVfxPhase::Flight))
        {
            const float thickness = family == BattleVfxFamily::Finger ? .30f
                : family == BattleVfxFamily::Palm ? .46f
                : family == BattleVfxFamily::Protection ? .34f
                : family == BattleVfxFamily::Sword || family == BattleVfxFamily::Whip ? .38f : .46f;
            return {{.54f, thickness}, .90f};
        }
        return {{.78f, .78f}, 1};
    }
    return {};
}

std::optional<BattleVfxProfile> battleWugongVfxProfile(int effectId)
{
    using namespace KysChess;
    using enum BattleVfxFamily;
    if (effectId == EFT_QI_PROJECTILE)
        return BattleVfxProfile{Finger, {255, 222, 152, 255}, 1, effectId};
    if (effectId == EFT_MERIDIAN_PROJECTILE)
        return BattleVfxProfile{Finger, {184, 255, 222, 255}, 1, effectId};
    if (effectId == EFT_PALM_PROJECTILE)
        return BattleVfxProfile{Palm, {180, 232, 255, 255}, 1, effectId};
    if (effectId == EFT_SHIELD_BLAST)
        return battleWugongVfxProfile(battleWugongEftId(Protection, BattleVfxPhase::Flight));
    const auto resolved = battleVfxFamilyForEft(effectId);
    if (!resolved) return std::nullopt;
    const auto family = *resolved;
    return BattleVfxProfile{family, battleWugongLightColor(family), 1,
        battleWugongEftId(family, BattleVfxPhase::Flight)};
}

int battleWugongEftId(const BattleVfxProfile& profile, BattleVfxPhase phase)
{
    using namespace KysChess;
    if (phase == BattleVfxPhase::Flight) return profile.flightEftId;
    if (phase == BattleVfxPhase::Cast)
    {
        if (profile.flightEftId == EFT_QI_PROJECTILE) return EFT_QI_CAST;
        if (profile.flightEftId == EFT_MERIDIAN_PROJECTILE) return EFT_MERIDIAN_CAST;
        if (profile.flightEftId == EFT_PALM_PROJECTILE) return EFT_PALM_CAST;
    }
    if (phase == BattleVfxPhase::Impact)
    {
        if (profile.flightEftId == EFT_QI_PROJECTILE || profile.flightEftId == EFT_PALM_PROJECTILE)
            return EFT_QI_IMPACT;
        if (profile.flightEftId == EFT_MERIDIAN_PROJECTILE) return EFT_MERIDIAN_IMPACT;
    }
    return battleWugongEftId(profile.family, phase);
}

float battleWugongBodyLength(const BattleVfxProfile& profile)
{
    const float length = profile.flightEftId == KysChess::EFT_QI_PROJECTILE ? 150
        : profile.flightEftId == KysChess::EFT_MERIDIAN_PROJECTILE ? 180
        : battleWugongBodyLength(profile.family) * profile.size;
    return length * battleVfxSpriteAppearance(profile.flightEftId).scale.x;
}

void mapBattleWugongVisuals(KysChess::Battle::BattlePresentationFrame& frame,
    const KysChess::ChessGameContent& content)
{
    using namespace KysChess::Battle;
    const auto magicFor = [&](int skillId) -> const KysChess::ChessMagicDefinition& {
        const auto* magic = content.magic(skillId);
        assert(magic && magic->BattleVisualEffectID >= 0);
        return *magic;
    };
    for (auto& event : frame.visualEvents)
    {
        if (event.skillId < 0) continue;
        const auto& magic = magicFor(event.skillId);
        switch (event.type)
        {
        case BattleVisualEventType::RoleEffect:
            if (event.roleEffectType != BattleRoleEffectType::Standard) break;
            if (event.effectId != magic.EffectID) break;
            event.effectId = magic.BattleVisualEffectID;
            event.visualEffectId = event.effectId;
            event.travelStyle = magic.BattleTravelStyle;
            break;
        case BattleVisualEventType::ProjectileSpawned:
        case BattleVisualEventType::ProjectileMoved:
        case BattleVisualEventType::ProjectileHit:
        case BattleVisualEventType::ProjectileExpired:
        case BattleVisualEventType::ProjectileTargetLost:
        case BattleVisualEventType::ProjectileBounced:
            // 獨立彈道已有明確 EFT，不覆寫成觸發武功的貼圖。
            if (event.visualEffectId == magic.EffectID)
                event.visualEffectId = magic.BattleVisualEffectID;
            break;
        default: break;
        }
    }
    for (auto& log : frame.logEvents)
        if (log.type == BattleLogEventType::Damage && log.skillId >= 0)
            log.visualEffectId = magicFor(log.skillId).BattleVisualEffectID;
}

KysChess::Battle::BattlePresentationColor battleWugongLightColor(BattleVfxFamily family)
{
    // 光照使用彩色邊緣，白色亮芯仍保留在原創貼圖，避免多色全部洗成白光。
    constexpr std::array<BattlePresentationColor, static_cast<size_t>(BattleVfxFamily::Count)> colors{{
        {255, 162, 72, 255}, {255, 196, 74, 255}, {82, 154, 255, 255},
        {255, 92, 70, 255}, {166, 112, 255, 255}, {54, 198, 203, 255},
        {219, 88, 255, 255}, {255, 201, 100, 255}, {255, 105, 37, 255},
        {79, 194, 255, 255}, {100, 225, 96, 255}, {95, 181, 255, 255},
        {255, 171, 54, 255}, {69, 222, 151, 255}, {100, 165, 255, 255},
        {134, 183, 228, 255}, {160, 193, 230, 255},
        {235, 52, 77, 255}, {255, 222, 161, 255}, {160, 218, 235, 255},
        {172, 220, 233, 255}, {183, 202, 250, 255}, {209, 230, 193, 255},
        {245, 205, 125, 255}, {202, 221, 231, 255}, {215, 181, 233, 255},
        {150, 195, 235, 255}, {185, 213, 238, 255}, {244, 218, 158, 255},
        {246, 215, 142, 255}, {182, 145, 235, 255}, {139, 221, 193, 255}
    }};
    return colors[static_cast<size_t>(family)];
}
