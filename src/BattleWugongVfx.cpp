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
enum class Link { Jagged, Straight, Ripple, Fine, Star };

struct SpriteShape
{
    float x, y, alpha;

    BattleVfxSpriteAppearance appearance() const { return {{x, y}, alpha}; }
};

struct FamilyDefinition
{
    int firstEft;
    int waveEft;
    BattlePresentationColor light;
    float size;
    float bodyLength;
    Link link;
    bool slash;
    SpriteShape flight, impact, cancel;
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

// 編譯時建立反查表。戰鬥中只需一次索引，也不依賴目錄的排列或 EFT 編號連續。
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
    assert(wave >= 0);
    return wave;
}

std::optional<BattleVfxFamily> battleVfxFamilyForEft(int effectId)
{
    if (effectId < 0 || static_cast<size_t>(effectId) >= FamilyByEft.size()) return std::nullopt;
    const auto family = FamilyByEft[effectId];
    if (family == BattleVfxFamily::Count) return std::nullopt;
    return family;
}

bool battleWugongUsesSlash(BattleVfxFamily family)
{
    return definition(family).slash;
}

BattleVfxGeometry battleConductionGeometry(BattleVfxFamily family, Pointf from, Pointf to, int frame, int seed,
    BattlePresentationColor color, float alpha)
{
    BattleVfxGeometry strokes;
    const auto link = definition(family).link;
    if (link == Link::Straight)
    {
        // 以一條棋路及落點棋子辨識傳導。
        BattleVfxShapes::line(strokes, from, to, color, 1.15f, alpha * .58f);
        return strokes;
    }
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
            : link == Link::Ripple ? envelope * std::sin(t * 8 + frame * .16f) * 7
            : link == Link::Fine ? jitter * 1.5f
            : link == Link::Star ? jitter * 3 : jitter * 6;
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
        const auto& style = definition(family);
        switch (static_cast<BattleVfxPhase>(eftId - style.firstEft))
        {
        case BattleVfxPhase::Cast: return {{.62f, .62f}, .90f};
        case BattleVfxPhase::Flight: return style.flight.appearance();
        case BattleVfxPhase::Impact: return style.impact.appearance();
        case BattleVfxPhase::Cancel: return style.cancel.appearance();
        default: std::unreachable();
        }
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
    const auto& spec = definition(family);
    return BattleVfxProfile{family, spec.light, spec.size,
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
        : definition(profile.family).bodyLength * profile.size;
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

void collectBattleVfxAssets(std::set<int>& assets, int effectId)
{
    if (effectId < 0) return;
    assets.insert(effectId);
    const auto profile = battleWugongVfxProfile(effectId);
    if (!profile) return;
    for (auto phase : {BattleVfxPhase::Cast, BattleVfxPhase::Flight, BattleVfxPhase::Impact,
        BattleVfxPhase::Cancel, BattleVfxPhase::Strike})
        assets.insert(battleWugongEftId(*profile, phase));
    const int wave = definition(profile->family).waveEft;
    if (wave >= 0) assets.insert(wave);
}
