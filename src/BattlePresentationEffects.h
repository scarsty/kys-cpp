#pragma once

#include "Engine.h"
#include "BattleWugongVfx.h"
#include "BattleFogOfWar.h"
#include "ChessEftIds.h"
#include "Point.h"
#include "TextureManager.h"
#include "battle/BattlePresentation.h"
#include "battle/BattleWaveGeometry.h"

#include <algorithm>
#include <cassert>
#include <deque>
#include <format>
#include <optional>
#include <string>
#include <vector>

struct BattleAreaEffectSnapshot
{
    // Uses the same simulation frames as area lifetimes; does not advance during death hitstop or slow-motion scene ticks.
    int frame{ };
    std::vector<KysChess::Battle::BattleAreaPresentation> areas;
};

struct BattleProjectileTrailSample
{
    Pointf position;
    int age{ };
    Pointf direction;
    float reveal = 1.0f;
};

inline constexpr int BattleProjectileTrailFrames = 6;
inline constexpr int BattleImpactLightFrames = 8;
inline constexpr int BattleTextLifetimeFrames = 30;
inline constexpr int BattleDamageMergeFrames = 10;
inline constexpr float BattleQiHeight = 78.0f;
inline constexpr float BattleQiHandReach = 40.0f;
inline constexpr int BattleMeleeStrikeFrames = 10;
inline constexpr int BattleConductionLinkFrames = 8;
inline constexpr float BattleQiBodyLength = 150.0f;

struct BattleAttackEffect
{
    Pointf Pos;
    Pointf Velocity;
    Pointf RenderDirection;
    Pointf Acceleration;
    Color Tint{ 255, 255, 255, 255 };
    KysChess::Battle::BattleRoleEffectType RoleEffectType = KysChess::Battle::BattleRoleEffectType::Standard;
    int Frame = 0;
    int TotalFrame = 1;
    int TotalEffectFrame = 1;
    std::string Path;
    int FollowUnitId = -1;
    int VisualAttackId = -1;
    int VisualEffectId = -1;
    int VisualOnly = 0;
    int VisualTeam = -1;
    int Through = 0;
    int SourceUnitId = -1;
    int TargetUnitId = -1;
    std::optional<BattleVfxProfile> WugongVfx;
    BattleVfxPhase WugongPhase = BattleVfxPhase::Flight;
    bool HasLaunchPose{ };
    bool UltimateCast{};
    KysChess::Battle::BattleAttackForm AttackForm{};
    float FanSlope = KysChess::Battle::BattleAttackTagConfig{}.fan.slope;
    Pointf TravelOrigin;
    Pointf TravelTarget;
    Pointf LaunchMuzzle;
    std::deque<BattleProjectileTrailSample> Trail;
    Pointf ImpactPosition;
    std::optional<Pointf> CrossCutDirection;
    bool TautCord{};
    int ImpactFrames{ };
    int SpiralMotion = 0;
    Pointf SpiralCenter;
    float SpiralRadius = 0.0f;
    float SpiralRadiusGrowth = 0.0f;
    float SpiralAngle = 0.0f;
    float SpiralAngularVelocity = 0.0f;

    void setEft(int num)
    {
        VisualEffectId = num;
        setPath(std::format("eft/eft{:03}", num));
    }

    void setPath(const std::string& path)
    {
        Path = path;
        TotalEffectFrame = TextureManager::getInstance()->getTextureGroupCount(Path);
    }

    int renderTeam() const
    {
        return VisualTeam;
    }
};

struct BattleTextEffect
{
    Pointf Pos;
    std::string Text;
    int Size = 15;
    int Frame = 0;
    int FollowUnitId = -1;
    Color color;
    int Type = 0;
    int DamageAmount{};
    int CriticalMultiplier{};
};

inline bool usesOrdinaryRangedArt(const BattleAttackEffect& effect)
{
    return effect.AttackForm == KysChess::Battle::BattleAttackForm::Ranged && effect.WugongVfx
        && !KysChess::isSignatureBattleEffect(effect.WugongVfx->flightEftId);
}

inline std::uint8_t battleAttackRenderAlpha(const BattleAttackEffect& effect)
{
    if (effect.FollowUnitId >= 0) return effect.Tint.a;
    assert(effect.TotalFrame > 0);
    // Ranged impacts play through the martial art's own frames before fading at the end; Six-Meridian keeps its original fade cadence.
    const bool rangedContact = effect.AttackForm == KysChess::Battle::BattleAttackForm::Ranged
        && effect.WugongPhase == BattleVfxPhase::Impact && effect.VisualEffectId != KysChess::EFT_MERIDIAN_IMPACT;
    int fadeFrames = rangedContact ? 3 : 8;
    if (usesOrdinaryRangedArt(effect))
    {
        // Flight reveals by clipping ahead of the hand plane; impact holds a bright core for the first four frames, then fades across the rest.
        if (effect.WugongPhase == BattleVfxPhase::Flight)
        {
            // Hand single-target projectiles off to the impact animation on contact so the tip does not poke through the target.
            if (!effect.Through && effect.ImpactFrames > 0) return 0;
            fadeFrames = 3;
        }
        if (effect.WugongPhase == BattleVfxPhase::Impact) fadeFrames = std::max(1, effect.TotalFrame - 4);
    }
    fadeFrames = std::min(fadeFrames, effect.TotalFrame);
    return static_cast<std::uint8_t>(effect.Tint.a
        * std::clamp(float(effect.TotalFrame - effect.Frame) / fadeFrames, 0.0f, 1.0f));
}

inline float battleProjectileReveal(const BattleAttackEffect& effect, Pointf head)
{
    if (effect.AttackForm != KysChess::Battle::BattleAttackForm::Ranged) return 1;
    const bool ray = effect.WugongVfx.has_value() || effect.VisualEffectId == KysChess::EFT_QI_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_MERIDIAN_PROJECTILE;
    if (!effect.HasLaunchPose || !ray) return 1.0f;
    auto direction = effect.RenderDirection;
    direction.normXYTo(1.0f);
    // Reveal only the portion past the shared hand plane, using forward-projected distance for flanking angles.
    const auto offset = head - effect.LaunchMuzzle;
    const float distance = offset.x * direction.x + offset.y * direction.y;
    const float bodyLength = effect.WugongVfx ? battleWugongBodyLength(*effect.WugongVfx)
        : effect.VisualEffectId == KysChess::EFT_MERIDIAN_PROJECTILE ? 180.0f : BattleQiBodyLength;
    return std::clamp(distance / bodyLength, 0.0f, 1.0f);
}

inline void recordBattleProjectilePosition(BattleAttackEffect& effect, Pointf position)
{
    if (effect.AttackForm != KysChess::Battle::BattleAttackForm::Ranged) return;
    if (effect.WugongPhase == BattleVfxPhase::Strike) return;
    // New assets already include a short tail so only the actual projectile is drawn; legacy assets still use positional afterimages.
    if (effect.WugongVfx) return;
    if (effect.HasLaunchPose && effect.Frame < 4) return;
    if ((position - effect.Pos).norm() > 0.5f)
    {
        const auto head = effect.Pos;
        effect.Trail.push_front({head, {}, effect.RenderDirection, battleProjectileReveal(effect, head)});
        if (effect.Trail.size() > 2) effect.Trail.pop_back();
    }
}

struct BattleAttackSpriteSample
{
    Pointf position;
    std::uint8_t alpha{ };
    bool trail{ };
    Pointf direction;
    float reveal = 1.0f;
};

inline bool battleAttackUsesDirectionalSprite(const BattleAttackEffect& effect)
{
    return effect.AttackForm != KysChess::Battle::BattleAttackForm::Ranged
        || effect.WugongVfx.has_value() || effect.VisualEffectId == KysChess::EFT_QI_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_QI_IMPACT
        || effect.VisualEffectId == KysChess::EFT_PALM_IMPACT
        || effect.VisualEffectId == KysChess::EFT_QI_CAST
        || effect.VisualEffectId == KysChess::EFT_PALM_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_PALM_CAST
        || KysChess::isMeridianBattleEffect(effect.VisualEffectId);
}

inline Color battleAttackLightColor(const BattleAttackEffect& effect)
{
    if (effect.WugongVfx)
    {
        const auto c = effect.WugongVfx->color;
        return {c.r, c.g, c.b, 255};
    }
    if (effect.RoleEffectType == KysChess::Battle::BattleRoleEffectType::FireCue) return {255, 152, 64, 255};
    if (KysChess::isMeridianBattleEffect(effect.VisualEffectId)) return {184, 255, 222, 255};
    return battleAttackUsesDirectionalSprite(effect) ? Color{255, 222, 160, 255} : Color{160, 212, 255, 255};
}

inline Pointf battleStrikePosition(const BattleAttackEffect& effect, Pointf position)
{
    if (effect.WugongPhase != BattleVfxPhase::Strike || effect.Frame >= 4 || effect.SourceUnitId < 0)
        return position;
    const float t = effect.Frame / 4.0f;
    return effect.LaunchMuzzle + (position - effect.LaunchMuzzle) * t;
}

inline void appendBattleAttackLights(std::vector<BattleFogLight>& lights, const BattleAttackEffect& effect, Pointf position)
{
    using KysChess::Battle::BattleAttackForm;
    const auto color = battleAttackLightColor(effect);
    const float alpha = battleAttackRenderAlpha(effect) / 255.0f * battleFormVfxScale(effect.AttackForm);
    if (KysChess::Battle::isBattleWave(effect.AttackForm) && effect.WugongPhase == BattleVfxPhase::Flight)
    {
        const float radius = (position - effect.TravelOrigin).norm();
        const int steps = effect.AttackForm == BattleAttackForm::Ring ? 12 : 4;
        const int samples = effect.AttackForm == BattleAttackForm::Ring ? steps : steps + 1;
        for (int i = 0; i < samples; ++i)
        {
            const auto point = KysChess::Battle::battleWaveFrontPoint(effect.AttackForm,
                effect.TravelOrigin, effect.RenderDirection, radius, float(i) / steps, effect.FanSlope);
            lights.push_back({point + Pointf{0, 0, 24},
                125, color, alpha * .30f, alpha * .75f});
        }
        return;
    }
    if (effect.AttackForm == BattleAttackForm::Chain && effect.WugongPhase == BattleVfxPhase::Flight)
    {
        const int steps = std::max(1, int((effect.TravelTarget - effect.TravelOrigin).norm() / 72));
        for (int i = 0; i <= steps; ++i)
            lights.push_back({effect.TravelOrigin + (effect.TravelTarget - effect.TravelOrigin) * (float(i) / steps)
                + Pointf{0, 0, BattleQiHeight}, 135, color, alpha * .35f, alpha * .85f});
        return;
    }
    const bool directional = battleAttackUsesDirectionalSprite(effect);
    const bool melee = effect.WugongPhase == BattleVfxPhase::Strike;
    position = battleStrikePosition(effect, position);
    const bool impact = effect.WugongPhase == BattleVfxPhase::Impact;
    const bool transient = effect.FollowUnitId >= 0 || melee || impact;
    const float age = std::min(1.0f, float(effect.Frame) / (melee ? BattleMeleeStrikeFrames : effect.TotalFrame));
    const float strength = transient ? (1 - age) * (1 - age) : .8f;
    if (impact && effect.ImpactFrames > 0)
    {
        // Contact flash stays anchored at the impact point and decays separately from body-height local lighting.
        const float fade = float(effect.ImpactFrames) / BattleImpactLightFrames;
        const float radius = usesOrdinaryRangedArt(effect) ? 80.0f : 115.2f;
        lights.push_back({effect.ImpactPosition, radius, color, 1.25f * fade * fade, 0});
    }
    if (directional) position.z += effect.AttackForm == BattleAttackForm::Fan ? 24 : BattleQiHeight;
    const float release = effect.HasLaunchPose ? std::min(1.0f, (effect.Frame + 1) / 3.0f) : 1.0f;
    lights.push_back({position, effect.UltimateCast ? 175.0f : 150.0f, color,
        impact ? 0.0f : strength * alpha * (effect.UltimateCast ? .65f : .40f),
        directional ? .95f * strength * alpha * release : .25f * strength * alpha});
}

// Both views share actual-position trails rather than extrapolating by velocity, preventing tails from clipping through walls after a bounce.
inline std::vector<BattleAttackSpriteSample> battleAttackSpriteSamples(
    const BattleAttackEffect& effect, Pointf position)
{
    const bool fadeIn = effect.HasLaunchPose && !usesOrdinaryRangedArt(effect);
    const auto alpha = static_cast<std::uint8_t>(battleAttackRenderAlpha(effect)
        * (fadeIn ? std::min(1.0f, (effect.Frame + 1) / 4.0f) : 1.0f));
    std::vector<BattleAttackSpriteSample> samples;
    samples.reserve(effect.Trail.size() + 1);
    for (const auto& trail : effect.Trail)
    {
        if (effect.WugongVfx) continue;
        samples.push_back({trail.position, static_cast<std::uint8_t>(alpha
            * (battleAttackUsesDirectionalSprite(effect) ? 0.045f : 0.22f)
            * (BattleProjectileTrailFrames - trail.age) / BattleProjectileTrailFrames), true, trail.direction, trail.reveal});
    }
    const auto head = battleStrikePosition(effect, position);
    samples.push_back({head, alpha, false, effect.RenderDirection, battleProjectileReveal(effect, head)});
    if (battleAttackUsesDirectionalSprite(effect))
        for (auto& sample : samples) sample.position.z += BattleQiHeight;
    return samples;
}

inline std::uint8_t battleTextRenderAlpha(const BattleTextEffect& effect)
{
    return static_cast<std::uint8_t>(effect.color.a
        * std::clamp(float(BattleTextLifetimeFrames - effect.Frame) / 8.0f, 0.0f, 1.0f));
}

inline constexpr int BattleRoleEchoInitialAlpha = 255;
inline constexpr float BattleRoleEchoOffset = 36.0f;
inline constexpr int BattleRoleEchoLingeringFrames = 4;

inline Color battleRoleEchoTint()
{
    return { 160, 225, 255, 255 };
}

struct BattleRoleEchoEffect
{
    int SourceUnitId = -1;
    int TargetUnitId = -1;
    int ActType = -1;
    int Frame{ };
    int TotalFrame = 1;
    int Alpha = BattleRoleEchoInitialAlpha;
    float Offset = BattleRoleEchoOffset;
};

inline int battleRoleEchoRenderAlpha(const BattleRoleEchoEffect& effect)
{
    assert(effect.TotalFrame > 0);
    if (effect.TotalFrame == 1)
    {
        return effect.Alpha;
    }
    const int frame = std::clamp(effect.Frame, 0, effect.TotalFrame - 1);
    return effect.Alpha * (effect.TotalFrame - 1 - frame) / (effect.TotalFrame - 1);
}

inline void advanceBattleVisualOnlyEffects(std::deque<BattleAttackEffect>& effects)
{
    for (auto& effect : effects)
    {
        if (effect.VisualOnly)
        {
            ++effect.Frame;
            if (effect.ImpactFrames > 0) --effect.ImpactFrames;
            for (auto& sample : effect.Trail) ++sample.age;
            std::erase_if(effect.Trail, [](const auto& sample) { return sample.age >= BattleProjectileTrailFrames; });
        }
    }
}

inline void advanceBattlePresentationEffects(std::deque<BattleAttackEffect>& effects, bool battleFrameAdvanced)
{
    if (!battleFrameAdvanced)
    {
        return;
    }

    advanceBattleVisualOnlyEffects(effects);
    std::erase_if(effects, [](const BattleAttackEffect& effect)
        {
            return effect.VisualOnly && effect.Frame >= effect.TotalFrame;
        });
}

inline void advanceBattleRoleEchoEffects(
    std::deque<BattleRoleEchoEffect>& effects,
    bool battleFrameAdvanced)
{
    if (!battleFrameAdvanced)
    {
        return;
    }
    for (auto& effect : effects)
    {
        ++effect.Frame;
    }
    std::erase_if(effects, [](const BattleRoleEchoEffect& effect)
        {
            return effect.Frame >= effect.TotalFrame;
        });
}
