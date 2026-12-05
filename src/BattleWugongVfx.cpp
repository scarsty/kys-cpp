#include "BattleWugongVfx.h"
#include "ChessEftIds.h"
#include "ChessGameContent.h"

#include <glaze/json.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <unordered_map>
#include <utility>

using KysChess::Battle::BattlePresentationColor;

namespace BattleVfxJsonFormat
{
constexpr auto kVfxJsonReadOptions = glz::opts{.error_on_unknown_keys = false};

struct ClipJson
{
    int start = 0;
    int count = 0;
    std::array<float, 2> scale{1.0f, 1.0f};
    float alpha = 1.0f;
};

struct WugongPhasesJson
{
    ClipJson cast;
    ClipJson flight;
    ClipJson impact;
    ClipJson dissipate;
    std::optional<ClipJson> strike;
    std::optional<ClipJson> wave;
};

struct WugongPackageJson
{
    int version = 1;
    bool signature = false;
    std::array<int, 3> light{255, 255, 255};
    float bodyLength = 0.0f;
    WugongPhasesJson phases;
};

struct CommonPackageJson
{
    int version = 1;
    std::map<std::string, ClipJson> clips;
};
} // namespace BattleVfxJsonFormat

namespace
{
using namespace BattleVfxJsonFormat;

BattleVfxClip toClip(const ClipJson& json)
{
    return {json.start, json.count, {json.scale[0], json.scale[1]}, json.alpha};
}

bool validClipRange(const ClipJson& clip, int frameCount)
{
    if (clip.start < 0 || clip.count <= 0) return false;
    if (frameCount >= 0 && clip.start > frameCount - clip.count) return false;
    return true;
}

constexpr std::array<std::pair<BattleCommonVfx, std::string_view>, static_cast<size_t>(BattleCommonVfx::Count)> CommonClipNames{{
    {BattleCommonVfx::Block, "block"},
    {BattleCommonVfx::Evade, "evade"},
    {BattleCommonVfx::DeathBlast, "death_blast"},
    {BattleCommonVfx::RescueCounter, "rescue_counter"},
    {BattleCommonVfx::FiveWheel, "five_wheel"},
    {BattleCommonVfx::PoisonSpread, "poison_spread"},
    {BattleCommonVfx::AreaFire, "area_fire"},
    {BattleCommonVfx::AreaSand, "area_sand"},
    {BattleCommonVfx::AreaWard, "area_ward"},
    {BattleCommonVfx::MeleeContact, "melee_contact"},
    {BattleCommonVfx::GroundSlam, "ground_slam"},
    {BattleCommonVfx::StatusApplied, "status_applied"},
    {BattleCommonVfx::StatusTick, "status_tick"},
    {BattleCommonVfx::StatusRemoved, "status_removed"},
    {BattleCommonVfx::StatusBreak, "status_break"},
    {BattleCommonVfx::StatusMana, "status_mana"},
    {BattleCommonVfx::StatusGuard, "status_guard"},
    {BattleCommonVfx::CueHeal, "cue_heal"},
    {BattleCommonVfx::CuePositive, "cue_positive"},
    {BattleCommonVfx::CueCleanse, "cue_cleanse"},
    {BattleCommonVfx::CueSword, "cue_sword"},
    {BattleCommonVfx::CueGuardian, "cue_guardian"},
    {BattleCommonVfx::CueFire, "cue_fire"},
    {BattleCommonVfx::DefaultWave, "default_wave"},
}};

struct BattleVfxCatalogState
{
    BattleVfxMetadataReader reader;
    std::unordered_map<int, BattleVfxProfile> profiles;
    std::optional<BattleCommonVfxPackage> common;
};

BattleVfxCatalogState& catalogState()
{
    static BattleVfxCatalogState state;
    return state;
}

uint8_t clampByte(int value)
{
    return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

} // namespace

std::string battleVfxGroupPath(int packageId)
{
    return std::format("battle_vfx/{}", packageId);
}

std::optional<BattleCommonVfx> battleCommonVfxForEft(int effectId)
{
    using namespace KysChess;
    switch (effectId)
    {
    case EFT_BLOCK: return BattleCommonVfx::Block;
    case EFT_EVADE: return BattleCommonVfx::Evade;
    case EFT_DEATH_BLAST: return BattleCommonVfx::DeathBlast;
    case EFT_RESCUE_COUNTER: return BattleCommonVfx::RescueCounter;
    case EFT_FIVE_WHEEL: return BattleCommonVfx::FiveWheel;
    case EFT_POISON_SPREAD: return BattleCommonVfx::PoisonSpread;
    case EFT_AREA_FIRE: return BattleCommonVfx::AreaFire;
    case EFT_AREA_SAND: return BattleCommonVfx::AreaSand;
    case EFT_AREA_WARD: return BattleCommonVfx::AreaWard;
    case EFT_HEAL: return BattleCommonVfx::CueHeal;
    case EFT_CUE_POSITIVE: return BattleCommonVfx::CuePositive;
    case EFT_CUE_CLEANSE: return BattleCommonVfx::CueCleanse;
    case EFT_CUE_SWORD: return BattleCommonVfx::CueSword;
    case EFT_CUE_GUARDIAN: return BattleCommonVfx::CueGuardian;
    case EFT_CUE_FIRE: return BattleCommonVfx::CueFire;
    default: return std::nullopt;
    }
}

BattleCommonVfx battleAreaCommonVfx(KysChess::Battle::BattleAreaVisualStyle style)
{
    using KysChess::Battle::BattleAreaVisualStyle;
    switch (style)
    {
    case BattleAreaVisualStyle::Sand: return BattleCommonVfx::AreaSand;
    case BattleAreaVisualStyle::ProtectiveWard: return BattleCommonVfx::AreaWard;
    case BattleAreaVisualStyle::Fire: return BattleCommonVfx::AreaFire;
    }
    return BattleCommonVfx::AreaFire;
}

int battleVfxPackageId(int effectId)
{
    if (effectId < 0) return -1;
    if (effectId == KysChess::EFT_SHIELD_BLAST) return KysChess::EFT_SHIELD_BLAST_VFX;
    if (battleCommonVfxForEft(effectId)) return -1;
    return effectId;
}

void collectBattleVfxGroups(std::set<std::string>& groups, int effectId)
{
    if (effectId < 0) return;
    if (battleCommonVfxForEft(effectId))
    {
        groups.emplace(BattleCommonVfxGroup);
        return;
    }
    const int packageId = battleVfxPackageId(effectId);
    if (packageId >= 0) groups.insert(battleVfxGroupPath(packageId));
}

std::optional<BattleVfxProfile> parseBattleVfxProfile(int id, std::string_view json, int frameCount)
{
    if (json.empty()) return std::nullopt;
    WugongPackageJson raw;
    if (glz::read<kVfxJsonReadOptions>(raw, json)) return std::nullopt;
    if (!validClipRange(raw.phases.cast, frameCount) || !validClipRange(raw.phases.flight, frameCount)
        || !validClipRange(raw.phases.impact, frameCount) || !validClipRange(raw.phases.dissipate, frameCount))
        return std::nullopt;
    if (raw.phases.strike && !validClipRange(*raw.phases.strike, frameCount)) return std::nullopt;
    if (raw.phases.wave && !validClipRange(*raw.phases.wave, frameCount)) return std::nullopt;
    BattleVfxProfile profile;
    profile.id = id;
    profile.signature = raw.signature;
    profile.color = {clampByte(raw.light[0]), clampByte(raw.light[1]), clampByte(raw.light[2]), 255};
    profile.bodyLength = raw.bodyLength;
    profile.cast = toClip(raw.phases.cast);
    profile.flight = toClip(raw.phases.flight);
    profile.impact = toClip(raw.phases.impact);
    profile.dissipate = toClip(raw.phases.dissipate);
    if (raw.phases.strike) profile.strike = toClip(*raw.phases.strike);
    if (raw.phases.wave) profile.wave = toClip(*raw.phases.wave);
    return profile;
}

std::optional<BattleCommonVfxPackage> parseBattleCommonVfxPackage(std::string_view json, int frameCount)
{
    if (json.empty()) return std::nullopt;
    CommonPackageJson raw;
    if (glz::read<kVfxJsonReadOptions>(raw, json)) return std::nullopt;
    BattleCommonVfxPackage package;
    for (const auto& [clip, name] : CommonClipNames)
    {
        const auto found = raw.clips.find(std::string(name));
        if (found == raw.clips.end() || !validClipRange(found->second, frameCount)) return std::nullopt;
        package.clips[static_cast<size_t>(clip)] = toClip(found->second);
    }
    return package;
}

void setBattleVfxMetadataReader(BattleVfxMetadataReader reader)
{
    auto& state = catalogState();
    state.reader = std::move(reader);
    state.profiles.clear();
    state.common.reset();
}

void clearBattleVfxCache()
{
    auto& state = catalogState();
    state.profiles.clear();
    state.common.reset();
}

void registerBattleVfxProfile(BattleVfxProfile profile)
{
    catalogState().profiles[profile.id] = std::move(profile);
}

void registerBattleCommonVfxPackage(BattleCommonVfxPackage package)
{
    catalogState().common = std::move(package);
}

std::optional<BattleVfxProfile> battleWugongVfxProfile(int effectId)
{
    const int packageId = battleVfxPackageId(effectId);
    if (packageId < 0) return std::nullopt;
    auto& state = catalogState();
    if (const auto found = state.profiles.find(packageId); found != state.profiles.end())
        return found->second;
    if (!state.reader) return std::nullopt;
    const auto meta = state.reader(battleVfxGroupPath(packageId));
    auto parsed = parseBattleVfxProfile(packageId, meta.json, meta.frameCount);
    if (!parsed) return std::nullopt;
    return state.profiles.emplace(packageId, std::move(*parsed)).first->second;
}

const BattleVfxClip& battleWugongClip(const BattleVfxProfile& profile, BattleVfxPhase phase)
{
    switch (phase)
    {
    case BattleVfxPhase::Cast: return profile.cast;
    case BattleVfxPhase::Flight: return profile.flight;
    case BattleVfxPhase::Impact: return profile.impact;
    case BattleVfxPhase::Strike: return profile.strike ? *profile.strike : profile.impact;
    case BattleVfxPhase::Dissipate: return profile.dissipate;
    }
    std::unreachable();
}

float battleWugongBodyLength(const BattleVfxProfile& profile)
{
    return profile.bodyLength * profile.flight.scale.x;
}

BattleVfxClip battleCommonVfxClip(BattleCommonVfx clip)
{
    auto& state = catalogState();
    if (!state.common && state.reader)
    {
        const auto meta = state.reader(BattleCommonVfxGroup);
        state.common = parseBattleCommonVfxPackage(meta.json, meta.frameCount);
    }
    if (!state.common) return {};
    return state.common->clips[static_cast<size_t>(clip)];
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
        if (event.impactEffectSoundId == magic.EffectID && magic.HitSoundID >= 0)
            event.impactEffectSoundId = magic.HitSoundID;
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
            // Standalone projectiles already specify an explicit VFX ID; do not overwrite with the triggering martial art's texture.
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
