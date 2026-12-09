#pragma once

#include "ChessGameContent.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace KysChess
{

inline constexpr float kBiomeKitSpriteScale = 0.5f;
inline constexpr int kFullMapEarthCanvasWidth = 64 * 36 * 2;
inline constexpr int kFullMapEarthCanvasHeight = 64 * 18 * 2;

bool supportsFullMapEarthCanvas(int maxTextureSize, bool legacyBrowser);

enum class BiomeKitPack : std::uint8_t
{
    None,
    PalaceEstate,
    SharedNature,
    MountainSect,
    SnowMountain,
    MountainCave,
};

std::string_view biomeKitTextureGroup(BiomeKitPack pack);

// Deterministic sprite ID contract matching tools/build_biome_kit.py.
namespace PalaceKitSprite
{
inline constexpr int kGroundCourtyardBase = 0;    // 0..15 (4x4 periodic: tx + ty * 4)
inline constexpr int kGroundTerraceBase = 16;     // 16..31 (4x4 periodic)
inline constexpr int kGroundCarpetBase = 32;      // 32..47 (4x4 periodic interior)
inline constexpr int kGroundCarpetBorderBase = 48; // 48..62 (exposed NESW mask 1..15)
inline constexpr int kCurbBase = 64;              // 64..78 (terrace edge mask 1..15)
inline constexpr int kStairsE = 80;
inline constexpr int kStairsS = 81;

inline constexpr int kExtWallBase = 96;           // 96..111 (NESW bitmask 0..15, parity 0)
inline constexpr int kExtWallNsParity1 = 112;     // bitmask 5, parity 1
inline constexpr int kExtWallEwParity1 = 113;     // bitmask 10, parity 1

inline constexpr int kBalustradeBase = 128;       // 128..143 (NESW bitmask 0..15, with post)
inline constexpr int kBalustradeNsSpan = 144;     // bitmask 5, span-only
inline constexpr int kBalustradeEwSpan = 145;     // bitmask 10, span-only

inline constexpr int kIntWallBase = 160;          // 160..175 (NESW bitmask 0..15)
inline constexpr int kIntDoorEw = 176;            // bitmask 10 carved palace double door
inline constexpr int kIntDoorNs = 177;            // bitmask 5 carved palace double door

inline constexpr int kBrazier = 192;
inline constexpr int kLantern = 193;
inline constexpr int kPineDwarf = 194;
inline constexpr int kWeaponRackSe = 195;
inline constexpr int kWeaponRackSw = 196;
inline constexpr int kStool = 197;
inline constexpr int kChest = 198;
inline constexpr int kPillar = 199;
inline constexpr int kWarDrum = 200;
inline constexpr int kArmchairSe = 201;
inline constexpr int kArmchairSw = 202;
inline constexpr int kBookshelfSe = 203;
inline constexpr int kBookshelfSw = 204;
inline constexpr int kWardrobeSe = 205;
inline constexpr int kWardrobeSw = 206;
inline constexpr int kDeskSe = 207;
inline constexpr int kDeskSw = 208;
inline constexpr int kScreenSe = 209;
inline constexpr int kBonsaiStand = 210;
inline constexpr int kFloorLamp = 211;
inline constexpr int kStoneLionSe = 212;
inline constexpr int kTeaTableBack = 213;
inline constexpr int kTeaTableFront = 214;
inline constexpr int kThroneBack = 215;
inline constexpr int kThroneFront = 216;
inline constexpr int kPaifangBack = 217;
inline constexpr int kPaifangFront = 218;
inline constexpr int kBanquet2x2 = 219;
inline constexpr int kMarbleTable2x2 = 220;
inline constexpr int kCanopyBed2x2 = 221;
inline constexpr int kCanopyBed2x2Flip = 222;
inline constexpr int kTeaTableXBack = 223;
inline constexpr int kTeaTableXFront = 224;
inline constexpr int kThroneXBack = 225;
inline constexpr int kThroneXFront = 226;
inline constexpr int kWallFinial = 227;
}    // namespace PalaceKitSprite

namespace NatureKitSprite
{
inline constexpr int kGroundGrassBase = 0;               // 0..15 (4x4 periodic)
inline constexpr int kGroundDirtBase = 16;               // 16..31 (4x4 periodic packed earth)

inline constexpr int kTreePine = 64;
inline constexpr int kTreeCypress = 65;
inline constexpr int kTreeMaple = 66;
inline constexpr int kTreeBamboo = 67;
inline constexpr int kTallGrass = 68;
inline constexpr int kTallGrassFlip = 69;
inline constexpr int kWildflowers = 70;
inline constexpr int kWildflowersFlip = 71;
inline constexpr int kBoulderGrey = 72;
inline constexpr int kBoulderBasin = 73;
inline constexpr int kTaihuRock = 74;

inline constexpr int kDirtOnGrassBlobBase = 80;          // 80..159 (8-neighbor corner code 1..80)
inline constexpr int kDirtOnGrassStraightAltBase = 160;  // 160..163 (parity-1 N/E/S/W S-curve)
inline constexpr int kGrassOnEarthBlobBase = 164;        // 164..243 (8-neighbor corner code 1..80)
inline constexpr int kGrassOnEarthStraightAltBase = 244; // 244..247 (parity-1 N/E/S/W S-curve)

inline constexpr int kDecalSteppingStones = 248;
inline constexpr int kDecalFallenLeaves = 249;
inline constexpr int kDecalPebbles = 250;
inline constexpr int kDecalCloverTuft = 251;
inline constexpr int kDecalSteppingStonesFlip = 252;
}    // namespace NatureKitSprite

namespace SectKitSprite
{
inline constexpr int kGroundLoamBase = 0;                // 0..15 (4x4 periodic dark loam)

inline constexpr int kWhiteWallBase = 32;                // 32..47 (NESW bitmask 0..15)
inline constexpr int kShaolinWallBase = 48;              // 48..63 (NESW bitmask 0..15)
inline constexpr int kTerracottaWallBase = 64;           // 64..79 (NESW bitmask 0..15)
inline constexpr int kStoneHallWallBase = 80;            // 80..95 (NESW bitmask 0..15)
inline constexpr int kWoodFenceBase = 96;                // 96..111 (NESW bitmask 0..15)

inline constexpr int kTreeBroadleaf = 112;
inline constexpr int kTreeBroadleafFlip = 113;
inline constexpr int kMeditationCushion = 114;
inline constexpr int kShaolinPlaque = 115;

inline constexpr int kLoamOnGrassBlobBase = 120;         // 120..199 (8-neighbor corner code 1..80)
inline constexpr int kLoamOnGrassStraightAltBase = 200;  // 200..203 (parity-1 N/E/S/W S-curve)
inline constexpr int kGrassOnLoamBlobBase = 204;         // 204..283 (8-neighbor corner code 1..80)
inline constexpr int kGrassOnLoamStraightAltBase = 284;  // 284..287 (parity-1 N/E/S/W S-curve)
inline constexpr int kLoamOnDirtBlobBase = 288;          // 288..367 (8-neighbor corner code 1..80)
inline constexpr int kLoamOnDirtStraightAltBase = 368;   // 368..371 (parity-1 N/E/S/W S-curve)
inline constexpr int kDirtOnLoamBlobBase = 372;          // 372..451 (8-neighbor corner code 1..80)
inline constexpr int kDirtOnLoamStraightAltBase = 452;   // 452..455 (parity-1 N/E/S/W S-curve)
}    // namespace SectKitSprite

namespace SnowKitSprite
{
inline constexpr int kGroundSnowBase = 0;         // 0..15 (4x4 periodic alpine snow)

inline constexpr int kTreeSpruce = 32;
inline constexpr int kTreeSpruceFlip = 33;
inline constexpr int kTreeSnowPine = 34;
inline constexpr int kTreeSnowPineFlip = 35;
inline constexpr int kTreeHemlock = 36;
inline constexpr int kTreeHemlockFlip = 37;
inline constexpr int kBoulderLarge = 38;
inline constexpr int kBoulderLargeFlip = 39;
inline constexpr int kBoulderMedium = 40;
inline constexpr int kBoulderSmall = 41;
}    // namespace SnowKitSprite

namespace CaveKitSprite
{
inline constexpr int kGroundCaveFloorBase = 0;    // 0..15 (4x4 periodic basalt flagstones)
inline constexpr int kCaveCapBase = 16;           // 16..31 (4x4 periodic elevated obsidian cap)
inline constexpr int kCaveCliffBase = 32;         // 32..47 (NESW bitmask 0..15 cliff walls)
}    // namespace CaveKitSprite

struct BiomeKitSpriteRef
{
    BiomeKitPack pack = BiomeKitPack::None;
    int spriteId = -1;

    bool valid() const { return pack != BiomeKitPack::None && spriteId >= 0; }
    bool operator==(const BiomeKitSpriteRef&) const = default;
};

struct BiomeKitCellLayers
{
    BiomeKitSpriteRef ground;
    BiomeKitSpriteRef groundOverlay;
    BiomeKitSpriteRef groundSecondaryOverlay;
    BiomeKitSpriteRef foregroundPrimary;
    BiomeKitSpriteRef foregroundSecondary;
    BiomeKitSpriteRef classicReplacement;
    bool occupied = false;
};

struct BiomeKitScenePlan
{
    static constexpr int kGridSize = 64;
    static constexpr int kCellCount = kGridSize * kGridSize;

    std::vector<BiomeKitPack> requiredPacks;
    std::vector<BiomeKitCellLayers> cells;

    const BiomeKitCellLayers& at(int x, int y) const;
    BiomeKitCellLayers& at(int x, int y);
};

// Battlefields rendered via 2x HiDPI modular biome kits instead of classic smap sprites.
bool hasBiomeKitBattlefield(int battlefieldId);
std::vector<BiomeKitPack> requiredBiomeKitPacksForBattlefield(int battlefieldId);
std::optional<BiomeKitScenePlan> resolveBattlefieldBiomeKit(const ChessBattlefieldDefinition& battlefield);

}    // namespace KysChess
