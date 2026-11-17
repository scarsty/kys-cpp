#pragma once

#include "Engine.h"
#include "BattleWugongVfx.h"
#include "ChessEftIds.h"
#include "Point.h"
#include "TextureManager.h"
#include "battle/BattlePresentation.h"

#include <algorithm>
#include <cassert>
#include <deque>
#include <format>
#include <optional>
#include <string>
#include <vector>

struct BattleAreaEffectSnapshot
{
    // 與區域壽命使用相同的模擬幀；不隨死亡停格或慢動作的場景更新前進。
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
inline constexpr int BattleImpactLightFrames = 10;
inline constexpr int BattleTextLifetimeFrames = 30;
inline constexpr float BattleQiHeight = 78.0f;
inline constexpr float BattleQiHandReach = 40.0f;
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
    Pointf LaunchMuzzle;
    std::deque<BattleProjectileTrailSample> Trail;
    Pointf ImpactPosition;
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
};

inline std::uint8_t battleAttackRenderAlpha(const BattleAttackEffect& effect)
{
    if (effect.FollowUnitId >= 0) return effect.Tint.a;
    assert(effect.TotalFrame > 0);
    const int fadeFrames = std::min(8, effect.TotalFrame);
    return static_cast<std::uint8_t>(effect.Tint.a
        * std::clamp(float(effect.TotalFrame - effect.Frame) / fadeFrames, 0.0f, 1.0f));
}

inline float battleProjectileReveal(const BattleAttackEffect& effect, Pointf head)
{
    // 劍弧與短刀刃是完整斬擊輪廓，不能用長光束的裁線把起步切成碎片。
    if (effect.WugongVfx && battleWugongUsesSlash(effect.WugongVfx->family)) return 1;
    const bool ray = effect.WugongVfx.has_value() || effect.VisualEffectId == KysChess::EFT_QI_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_MERIDIAN_PROJECTILE;
    if (!effect.HasLaunchPose || !ray) return 1.0f;
    auto direction = effect.RenderDirection;
    direction.normXYTo(1.0f);
    // 只揭露已離開共用手部平面的部分，側翼方向使用前向投影距離。
    const auto offset = head - effect.LaunchMuzzle;
    const float distance = offset.x * direction.x + offset.y * direction.y;
    const float bodyLength = effect.WugongVfx ? battleWugongBodyLength(*effect.WugongVfx)
        : effect.VisualEffectId == KysChess::EFT_MERIDIAN_PROJECTILE ? 180.0f : BattleQiBodyLength;
    return std::clamp(distance / bodyLength, 0.0f, 1.0f);
}

inline void recordBattleProjectilePosition(BattleAttackEffect& effect, Pointf position)
{
    if (effect.WugongPhase == BattleVfxPhase::Strike) return;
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
    return effect.WugongVfx.has_value() || effect.VisualEffectId == KysChess::EFT_QI_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_QI_IMPACT
        || effect.VisualEffectId == KysChess::EFT_QI_CAST
        || effect.VisualEffectId == KysChess::EFT_PALM_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_PALM_CAST
        || KysChess::isMeridianBattleEffect(effect.VisualEffectId);
}

// 兩種視角共用實際位置殘影；不以速度外推，以免反彈後尾跡穿牆。
inline std::vector<BattleAttackSpriteSample> battleAttackSpriteSamples(
    const BattleAttackEffect& effect, Pointf position)
{
    const auto alpha = static_cast<std::uint8_t>(battleAttackRenderAlpha(effect)
        * (effect.HasLaunchPose ? std::min(1.0f, (effect.Frame + 1) / 4.0f) : 1.0f));
    std::vector<BattleAttackSpriteSample> samples;
    samples.reserve(effect.Trail.size() + 1);
    for (const auto& trail : effect.Trail)
    {
        if (effect.WugongVfx && battleWugongUsesSlash(effect.WugongVfx->family)) continue;
        samples.push_back({trail.position, static_cast<std::uint8_t>(alpha
            * (battleAttackUsesDirectionalSprite(effect) ? 0.045f : 0.22f)
            * (BattleProjectileTrailFrames - trail.age) / BattleProjectileTrailFrames), true, trail.direction, trail.reveal});
    }
    const auto head = position;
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
