#pragma once

#include "Engine.h"
#include "Point.h"
#include "TextureManager.h"
#include "battle/BattlePresentation.h"

#include <algorithm>
#include <cassert>
#include <deque>
#include <format>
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
};

inline constexpr int BattleProjectileTrailFrames = 6;
inline constexpr int BattleImpactLightFrames = 6;
inline constexpr int BattleTextLifetimeFrames = 30;

struct BattleAttackEffect
{
    Pointf Pos;
    Pointf Velocity;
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
};

inline std::uint8_t battleAttackRenderAlpha(const BattleAttackEffect& effect)
{
    if (effect.FollowUnitId >= 0) return effect.Tint.a;
    assert(effect.TotalFrame > 0);
    const int fadeFrames = std::min(8, effect.TotalFrame);
    return static_cast<std::uint8_t>(effect.Tint.a
        * std::clamp(float(effect.TotalFrame - effect.Frame) / fadeFrames, 0.0f, 1.0f));
}

inline void recordBattleProjectilePosition(BattleAttackEffect& effect, Pointf position)
{
    if ((position - effect.Pos).norm() > 0.5f)
    {
        effect.Trail.push_front({effect.Pos});
        if (effect.Trail.size() > 4) effect.Trail.pop_back();
    }
}

struct BattleAttackSpriteSample
{
    Pointf position;
    std::uint8_t alpha{ };
    bool trail{ };
};

// 兩種視角共用實際位置殘影；不以速度外推，以免反彈後尾跡穿牆。
inline std::vector<BattleAttackSpriteSample> battleAttackSpriteSamples(
    const BattleAttackEffect& effect, Pointf position)
{
    const auto alpha = battleAttackRenderAlpha(effect);
    std::vector<BattleAttackSpriteSample> samples;
    samples.reserve(effect.Trail.size() + 1);
    for (const auto& trail : effect.Trail)
    {
        samples.push_back({trail.position, static_cast<std::uint8_t>(alpha * 0.22f
            * (BattleProjectileTrailFrames - trail.age) / BattleProjectileTrailFrames), true});
    }
    samples.push_back({position, alpha, false});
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
