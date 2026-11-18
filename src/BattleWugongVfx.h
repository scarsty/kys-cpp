#pragma once

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <span>
#include <optional>
#include <vector>

namespace KysChess { class ChessGameContent; }

enum class BattleVfxFamily
{
    Palm, Finger, Sword, Blade, Staff, Whip, Claw, Sound, Fire, Frost, Poison, Taiji, Dragon, Healing, Protection,
    SwordSlash, SwordArc, BloodBlade, DuguNineSwords, SevenStar,
    ColdPalmWave, ThunderSwordChain, QinSoundRing, SixYangWave, EmptyFistRing,
    FallenPetalWave, VoidBladeWave, TaijiRing, VajraRing,
    SevenStarChain, PhantomYinChain, JadeFluteChain, Count
};

enum class BattleVfxPhase { Cast, Flight, Impact, Cancel, Strike };

inline constexpr int BattleWugongFirstEft = 240;
inline constexpr int BattleWugongLastEft = 319;
inline constexpr int BattleWugongExtendedFirstEft = 333;
inline constexpr int BattleWugongExtendedLastEft = 380;
inline constexpr int BattleWaveFirstEft = 400;
inline constexpr int BattleStatusFirstEft = 321;
inline constexpr int BattleStatusLastEft = 328;

constexpr int battleWugongEftId(BattleVfxFamily family, BattleVfxPhase phase)
{
    const int index = static_cast<int>(family);
    return (index < 20 ? BattleWugongFirstEft + index * 4 : BattleWugongExtendedFirstEft + (index - 20) * 4)
        + static_cast<int>(phase == BattleVfxPhase::Strike ? BattleVfxPhase::Impact : phase);
}

constexpr int battleWaveEftId(BattleVfxFamily family)
{
    return BattleWaveFirstEft + static_cast<int>(family);
}

constexpr std::optional<BattleVfxFamily> battleVfxFamilyForEft(int effectId)
{
    if (effectId >= BattleWugongFirstEft && effectId <= BattleWugongLastEft)
        return static_cast<BattleVfxFamily>((effectId - BattleWugongFirstEft) / 4);
    if (effectId >= BattleWugongExtendedFirstEft && effectId <= BattleWugongExtendedLastEft)
        return static_cast<BattleVfxFamily>(20 + (effectId - BattleWugongExtendedFirstEft) / 4);
    return std::nullopt;
}

constexpr float battleWugongBodyLength(BattleVfxFamily family)
{
    if (family == BattleVfxFamily::SwordSlash || family == BattleVfxFamily::SwordArc) return 138.0f;
    if (family == BattleVfxFamily::BloodBlade) return 170.0f;
    if (family == BattleVfxFamily::DuguNineSwords) return 184.0f;
    if (family == BattleVfxFamily::SevenStar) return 137.0f;
    return family == BattleVfxFamily::Dragon ? 211.0f
        : family == BattleVfxFamily::Palm || family == BattleVfxFamily::Sound
        || family == BattleVfxFamily::Taiji || family == BattleVfxFamily::Protection ? 148.0f : 184.0f;
}

constexpr bool battleWugongUsesSlash(BattleVfxFamily family)
{
    return family == BattleVfxFamily::SwordSlash || family == BattleVfxFamily::SwordArc
        || family == BattleVfxFamily::BloodBlade || family == BattleVfxFamily::DuguNineSwords
        || family == BattleVfxFamily::ThunderSwordChain || family == BattleVfxFamily::VoidBladeWave
        || family == BattleVfxFamily::SevenStarChain || family == BattleVfxFamily::JadeFluteChain;
}

struct BattleVfxProfile
{
    BattleVfxFamily family{};
    KysChess::Battle::BattlePresentationColor color;
    float size = 1.0f;
    int flightEftId{};
};

struct BattleVfxStroke
{
    Pointf from;
    Pointf to;
    KysChess::Battle::BattlePresentationColor color;
    float width = 1.0f;
};

using BattleVfxGeometry = std::vector<BattleVfxStroke>;

BattleVfxGeometry battleConductionGeometry(BattleVfxFamily family, Pointf from, Pointf to, int frame, int seed,
    KysChess::Battle::BattlePresentationColor color, float alpha = 1);

struct BattleVfxProjection
{
    Pointf anchor;
    float angle{};
    float scale = 1.0f;
};

struct BattleVfxSprite
{
    int eftId{};
    int frame{};
    Pointf offset;
    float scale = 1.0f;
    float alpha = 1.0f;
    int durationFrames{};
};

// 長度與橫截面分開控制；齊射時維持亮芯可讀，不以大片光霧遮住棋子。
struct BattleVfxSpriteAppearance
{
    Pointf scale{1, 1};
    float alpha = 1;
};

BattleVfxSpriteAppearance battleVfxSpriteAppearance(int eftId);

std::optional<BattleVfxProfile> battleWugongVfxProfile(int effectId);
int battleWugongEftId(const BattleVfxProfile& profile, BattleVfxPhase phase);
float battleWugongBodyLength(const BattleVfxProfile& profile);
// 僅在 GUI 邊界解析武功配置；模擬使用的命中音效與結算資料不變。
void mapBattleWugongVisuals(KysChess::Battle::BattlePresentationFrame& frame,
    const KysChess::ChessGameContent& content);
KysChess::Battle::BattlePresentationColor battleWugongLightColor(BattleVfxFamily family);

namespace BattleVfxShapes
{
void line(BattleVfxGeometry& out, Pointf from, Pointf to,
    KysChess::Battle::BattlePresentationColor color, float width = 1.0f, float alpha = 1.0f);
void arc(BattleVfxGeometry& out, Pointf center, float radiusX, float radiusY,
    float start, float sweep, KysChess::Battle::BattlePresentationColor color,
    float width = 1.0f, float alpha = 1.0f);
}
