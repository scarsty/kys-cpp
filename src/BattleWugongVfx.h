#pragma once

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <set>
#include <optional>
#include <vector>

namespace KysChess { class ChessGameContent; }

enum class BattleVfxFamily
{
#define WUGONG_FAMILY(name, ...) name,
#include "BattleWugongFamilies.inc"
#undef WUGONG_FAMILY
    Count
};

enum class BattleVfxPhase { Cast, Flight, Impact, Dissipate, Strike };

inline constexpr int BattleStatusFirstEft = 321;
inline constexpr int BattleStatusLastEft = 328;

int battleWugongEftId(BattleVfxFamily family, BattleVfxPhase phase);
int battleWaveEftId(BattleVfxFamily family);
std::optional<BattleVfxFamily> battleVfxFamilyForEft(int effectId);
// 收集執行時可繪製的分鏡、近戰短擊與波前，也支援獨立單組 EFT。
void collectBattleVfxAssets(std::set<int>& assets, int effectId, bool needsWave = false);

struct BattleVfxProfile
{
    BattleVfxFamily family{};
    KysChess::Battle::BattlePresentationColor color;
    int flightEftId{};
};

// 波前與多目標接觸共用較小的顯示比例，以免覆蓋棋子。
constexpr float battleFormVfxScale(KysChess::Battle::BattleAttackForm form)
{
    using enum KysChess::Battle::BattleAttackForm;
    switch (form)
    {
    case Ring: return .62f;
    case Fan: return .72f;
    case Chain: return .80f;
    default: return 1;
    }
}

struct BattleVfxStroke
{
    Pointf from;
    Pointf to;
    KysChess::Battle::BattlePresentationColor color;
    float width = 1.0f;
};

using BattleVfxGeometry = std::vector<BattleVfxStroke>;

BattleVfxGeometry battleConductionGeometry(Pointf from, Pointf to, int frame, int seed,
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

namespace BattleVfxShapes
{
void line(BattleVfxGeometry& out, Pointf from, Pointf to,
    KysChess::Battle::BattlePresentationColor color, float width = 1.0f, float alpha = 1.0f);
void arc(BattleVfxGeometry& out, Pointf center, float radiusX, float radiusY,
    float start, float sweep, KysChess::Battle::BattlePresentationColor color,
    float width = 1.0f, float alpha = 1.0f);
}
