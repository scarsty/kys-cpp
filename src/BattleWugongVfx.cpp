#include "BattleWugongVfx.h"
#include "ChessEftIds.h"
#include "ChessGameContent.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <numbers>
#include <utility>

using KysChess::Battle::BattlePresentationColor;

namespace
{
struct FamilyDefinition
{
    int firstEft;
    int waveEft;
    BattlePresentationColor light;
    float bodyLength;
};

constexpr BattlePresentationColor lightColor(unsigned rgb)
{
    return {static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb), 255};
}

constexpr FamilyDefinition Families[] = {
#define WUGONG_FAMILY(name, ...) {__VA_ARGS__},
#include "BattleWugongFamilies.inc"
#undef WUGONG_FAMILY
};

constexpr const FamilyDefinition& definition(BattleVfxFamily family)
{
    return Families[static_cast<size_t>(family)];
}

// Build reverse lookup table at compile time for O(1) runtime lookup without relying on catalog order or contiguous EFT IDs.
constexpr auto FamilyByEft = [] {
    constexpr int last = std::ranges::max(Families, {}, &FamilyDefinition::firstEft).firstEft + 3;
    std::array<BattleVfxFamily, last + 1> result;
    result.fill(BattleVfxFamily::Count);
    for (size_t i = 0; i < std::size(Families); ++i)
        for (int phase = 0; phase < 4; ++phase)
            result[Families[i].firstEft + phase] = static_cast<BattleVfxFamily>(i);
    return result;
}();

}

int battleWugongEftId(BattleVfxFamily family, BattleVfxPhase phase)
{
    const auto asset = phase == BattleVfxPhase::Strike ? BattleVfxPhase::Impact : phase;
    return definition(family).firstEft + static_cast<int>(asset);
}

int battleWaveEftId(BattleVfxFamily family)
{
    const int wave = definition(family).waveEft;
    // Switching a martial art to wave form immediately uses the shared wavefront; geometry is always driven by the active tag.
    return wave >= 0 ? wave : definition(BattleVfxFamily::Eft241).waveEft;
}

std::optional<BattleVfxFamily> battleVfxFamilyForEft(int effectId)
{
    if (effectId < 0 || static_cast<size_t>(effectId) >= FamilyByEft.size()) return std::nullopt;
    const auto family = FamilyByEft[effectId];
    if (family == BattleVfxFamily::Count) return std::nullopt;
    return family;
}

BattleVfxGeometry battleConductionGeometry(Pointf from, Pointf to, int frame, int seed,
    BattlePresentationColor color, float alpha)
{
    BattleVfxGeometry strokes;
    const auto direction = to - from;
    auto side = Pointf{-direction.y, direction.x};
    side.normXYTo(1);
    const int count = std::clamp(int(direction.norm() / 24), 3, 20);
    const BattlePresentationColor core{static_cast<uint8_t>((color.r + 255) / 2),
        static_cast<uint8_t>((color.g + 255) / 2), static_cast<uint8_t>((color.b + 255) / 2), color.a};
    // Each bounce sends one bright core toward the target while the remaining thin filament fades over its normal lifetime.
    const float pulse = (frame + .5f) / 3.0f;
    strokes.reserve(count * 2);
    auto previous = from;
    for (int i = 1; i <= count; ++i)
    {
        const float t = float(i) / count;
        const auto hash = static_cast<std::uint32_t>(seed * 97 + i * 101 + frame / 2 * 53);
        const float jitter = (int((hash * 2654435761u) >> 26) - 32) / 32.0f;
        const float bend = i == count ? 0 : jitter * 5.0f;
        const auto next = from + direction * t + side * bend;
        BattleVfxShapes::line(strokes, previous, next, color, 2.6f, alpha * .90f);
        const float highlight = 1.0f - std::abs((i - .5f) / count - pulse) * 3.0f;
        if (highlight > 0)
            BattleVfxShapes::line(strokes, previous, next, core, 1.4f, alpha * highlight);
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
    case EFT_QI_PROJECTILE: return {{.65f, 1.5f}, 1};
    case EFT_MERIDIAN_PROJECTILE: return {{.54f, .48f}, 1};
    case EFT_PALM_PROJECTILE: return {{.62f, .46f}, 1};
    case EFT_QI_CAST: return {{.8f, .8f}, .9f};
    case EFT_MERIDIAN_CAST: return {{.68f, .68f}, .85f};
    case EFT_PALM_CAST: return {{.55f, .55f}, .8f};
    case EFT_QI_IMPACT: return {{.82f, .82f}, 1};
    case EFT_PALM_IMPACT: return {{.82f, .82f}, 1};
    case EFT_MERIDIAN_IMPACT: return {{.72f, .72f}, 1};
    case 249: return {{.28f, .28f}, 1}; // Bixie Sword straight thrust
    case 277: return {{.28f, .34f}, 1}; // Xueshan icy blade
    case 261: return {{.54f, .35f}, 1}; // Keep whip-tip curvature with a narrower cross-section
    }
    if (const auto resolved = battleVfxFamilyForEft(eftId))
    {
        const auto family = *resolved;
        const auto& style = definition(family);
        switch (static_cast<BattleVfxPhase>(eftId - style.firstEft))
        {
        case BattleVfxPhase::Cast: return {{.62f, .62f}, .90f};
        case BattleVfxPhase::Flight: return {{.54f, .46f}, 1};
        case BattleVfxPhase::Impact: return {{.74f, .74f}, 1};
        case BattleVfxPhase::Dissipate: return {{.78f, .78f}, .85f};
        default: std::unreachable();
        }
    }
    return {};
}

std::optional<BattleVfxProfile> battleWugongVfxProfile(int effectId)
{
    using namespace KysChess;
    if (isSignatureBattleEffect(effectId))
    {
        BattlePresentationColor color{};
        switch (effectId)
        {
#define WUGONG_FAMILY(...)
#define WUGONG_SIGNATURE_LIGHT(eft, rgb) case eft: color = lightColor(rgb); break;
#include "BattleWugongFamilies.inc"
#undef WUGONG_SIGNATURE_LIGHT
#undef WUGONG_FAMILY
        }
        const auto family = effectId == EFT_PALM_PROJECTILE ? BattleVfxFamily::Eft241 : BattleVfxFamily::Eft245;
        return BattleVfxProfile{family, color, effectId};
    }
    if (effectId == EFT_SHIELD_BLAST)
        return battleWugongVfxProfile(battleWugongEftId(BattleVfxFamily::Eft297, BattleVfxPhase::Flight));
    const auto resolved = battleVfxFamilyForEft(effectId);
    if (!resolved) return std::nullopt;
    const auto family = *resolved;
    const auto& spec = definition(family);
    return BattleVfxProfile{family, spec.light,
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
        if (profile.flightEftId == EFT_QI_PROJECTILE) return EFT_QI_IMPACT;
        if (profile.flightEftId == EFT_PALM_PROJECTILE) return EFT_PALM_IMPACT;
        if (profile.flightEftId == EFT_MERIDIAN_PROJECTILE) return EFT_MERIDIAN_IMPACT;
    }
    return battleWugongEftId(profile.family, phase);
}

float battleWugongBodyLength(const BattleVfxProfile& profile)
{
    const float length = profile.flightEftId == KysChess::EFT_QI_PROJECTILE ? 150
        : profile.flightEftId == KysChess::EFT_MERIDIAN_PROJECTILE ? 180
        : definition(profile.family).bodyLength;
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
        case BattleVisualEventType::PullContact:
            event.visualEffectId = magic.BattleVisualEffectID;
            break;
        case BattleVisualEventType::RoleEffect:
            if (event.roleEffectType != BattleRoleEffectType::Standard) break;
            if (event.effectId != magic.EffectID) break;
            event.effectId = magic.BattleVisualEffectID;
            event.visualEffectId = event.effectId;
            break;
        case BattleVisualEventType::ProjectileSpawned:
        case BattleVisualEventType::ProjectileMoved:
        case BattleVisualEventType::ProjectileHit:
        case BattleVisualEventType::ProjectileExpired:
        case BattleVisualEventType::ProjectileTargetLost:
        case BattleVisualEventType::ProjectileBounced:
            // Standalone projectiles already specify an explicit EFT; do not overwrite with the triggering martial art's texture.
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

void collectBattleVfxAssets(std::set<int>& assets, int effectId, bool needsWave)
{
    if (effectId < 0) return;
    assets.insert(effectId);
    const auto profile = battleWugongVfxProfile(effectId);
    if (!profile) return;
    for (auto phase : {BattleVfxPhase::Cast, BattleVfxPhase::Flight, BattleVfxPhase::Impact,
        BattleVfxPhase::Dissipate, BattleVfxPhase::Strike})
        assets.insert(battleWugongEftId(*profile, phase));
    const int wave = definition(profile->family).waveEft;
    if (needsWave || wave >= 0) assets.insert(battleWaveEftId(profile->family));
}
