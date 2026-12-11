#ifndef KYS_SRC_BATTLE_WUGONG_VFX_H
#define KYS_SRC_BATTLE_WUGONG_VFX_H

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace KysChess { class ChessGameContent; }

enum class BattleVfxPhase { Cast, Flight, Impact, Dissipate, Strike };

enum class BattleCommonVfx
{
    Block,
    Evade,
    DeathBlast,
    RescueCounter,
    FiveWheel,
    PoisonSpread,
    AreaFire,
    AreaSand,
    AreaWard,
    MeleeContact,
    GroundSlam,
    StatusApplied,
    StatusTick,
    StatusRemoved,
    StatusBreak,
    StatusMana,
    StatusGuard,
    CueHeal,
    CuePositive,
    CueCleanse,
    CueSword,
    CueGuardian,
    CueFire,
    DefaultWave,
    Count
};

inline const std::string BattleCommonVfxGroup = "battle_vfx/common";

struct BattleVfxClip
{
    int start{};
    int count{};
    Pointf scale{1.0f, 1.0f};
    float alpha = 1.0f;
};

struct BattleVfxProfile
{
    int id{};
    bool signature{};
    KysChess::Battle::BattlePresentationColor color;
    float bodyLength{};
    BattleVfxClip cast;
    BattleVfxClip flight;
    BattleVfxClip impact;
    BattleVfxClip dissipate;
    std::optional<BattleVfxClip> strike;
    std::optional<BattleVfxClip> wave;
};

struct BattleCommonVfxPackage
{
    std::array<BattleVfxClip, static_cast<size_t>(BattleCommonVfx::Count)> clips{};
};

std::string battleVfxGroupPath(int packageId);
int battleVfxPackageId(int effectId);
std::optional<BattleCommonVfx> battleCommonVfxForEft(int effectId);
BattleCommonVfx battleAreaCommonVfx(KysChess::Battle::BattleAreaVisualStyle style);
void collectBattleVfxGroups(std::set<std::string>& groups, int effectId);

struct BattleVfxMetadata
{
    std::string json;
    int frameCount = -1;
};

std::optional<BattleVfxProfile> parseBattleVfxProfile(int id, std::string_view json, int frameCount = -1);
std::optional<BattleCommonVfxPackage> parseBattleCommonVfxPackage(std::string_view json, int frameCount = -1);

using BattleVfxMetadataReader = std::function<BattleVfxMetadata(std::string_view groupPath)>;
void setBattleVfxMetadataReader(BattleVfxMetadataReader reader);
void clearBattleVfxCache();
void invalidateBattleVfxGroup(std::string_view group);
void registerBattleVfxProfile(BattleVfxProfile profile);
void registerBattleCommonVfxPackage(BattleCommonVfxPackage package);

std::optional<BattleVfxProfile> battleWugongVfxProfile(int effectId);
const BattleVfxClip& battleWugongClip(const BattleVfxProfile& profile, BattleVfxPhase phase);
float battleWugongBodyLength(const BattleVfxProfile& profile);
BattleVfxClip battleCommonVfxClip(BattleCommonVfx clip);

// Wavefronts and multi-target contacts share a smaller scale so they do not obscure units.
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
    BattleCommonVfx clip{};
    int frame{};
    Pointf offset;
    float scale = 1.0f;
    float alpha = 1.0f;
    int durationFrames{};
};

// Resolve martial-art visual and hit-SFX config at the GUI boundary; simulation resolution data stays unchanged.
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

#endif // KYS_SRC_BATTLE_WUGONG_VFX_H
