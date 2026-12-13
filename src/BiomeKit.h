#ifndef KYS_SRC_BIOME_KIT_H
#define KYS_SRC_BIOME_KIT_H

#include "ChessGameContent.h"
#include "Point.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace KysChess
{

inline constexpr float kBiomeKitSpriteScale = 0.5f;
inline constexpr float kClassicTileCenterOffsetPx = 16.0f; // classic_center_offset_y in the kit packer
inline constexpr std::string_view kBiomeKitSchemaFilename = "kit_schema.txt";
inline constexpr std::string_view kBiomeKitExpectedSchemaTag = "biome-kit-v5";
inline constexpr int kFullMapEarthCanvasWidth = 64 * 36 * 2;
inline constexpr int kFullMapEarthCanvasHeight = 64 * 18 * 2;

bool supportsFullMapEarthCanvas(int maxTextureSize, bool legacyBrowser);
bool isBiomeKitTextureGroup(std::string_view group);
bool validateBiomeKitSchemaContent(std::string_view content);

enum class BiomeKitPack : std::uint8_t
{
    None,
    PalaceEstate,
    SharedNature,
    MountainSect,
    SnowMountain,
    MountainCave,
    Riverside,
    ChessHubs,
};

enum class BiomeThemeOverride : std::uint8_t
{
    None,
    SpringBamboo,
    JiangnanRiverside,
    SongshanAutumn,
    SnowPeak,
    PalaceFinale,
    SanctumGauntlet,
    PeachValley,
    StarTerrace,
};

enum class CaveStyle : std::uint8_t { Torch, Skylight, Spring, Observatory, Volcanic };

constexpr CaveStyle caveStyleForTheme(BiomeThemeOverride theme)
{
    using enum BiomeThemeOverride;
    switch (theme)
    {
    case SpringBamboo: case PeachValley: case SnowPeak: return CaveStyle::Skylight;
    case JiangnanRiverside: return CaveStyle::Spring;
    case StarTerrace: return CaveStyle::Observatory;
    case SanctumGauntlet: return CaveStyle::Volcanic;
    default: return CaveStyle::Torch;
    }
}

const std::string& biomeKitTextureGroup(BiomeKitPack pack);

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
inline constexpr int kStoneLionSw = 228;
inline constexpr int kPaperIntWallSide = 240;
inline constexpr int kPaperIntDoorSide = 241;
inline constexpr int kPaperPillarSide = 242;
inline constexpr int kPaperIntWallCap = 243;
inline constexpr int kPaperBalustradeSide = 244;
inline constexpr int kPaperBalustradeCap = 245;
inline constexpr int kPaperPillarFinial = 246;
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

// High-contrast 2x2 bamboo grove variants (interlocking clumps + flipped silhouettes).
inline constexpr int kTreeBambooArch = 256;
inline constexpr int kTreeBambooCross = 257;
inline constexpr int kTreeBambooBush = 258;
inline constexpr int kTreeBambooArchFlip = 259;
inline constexpr int kTreeBambooCrossFlip = 260;
inline constexpr int kTreeBambooBushFlip = 261;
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

inline constexpr int kGroundWoodPlankBase = 288;         // 288..303 (4x4 periodic SubMap 53 cedar cabin floor)
inline constexpr int kGroundBluestoneBase = 304;         // 304..319 (4x4 periodic Kongtong / arena bluestone)
inline constexpr int kGroundTempleStoneBase = 320;       // 320..335 (4x4 periodic Shaolin / arena warm flagstones)
inline constexpr int kGroundGraniteRidgeBase = 336;      // 336..351 (4x4 periodic Taishan alpine granite)

inline constexpr int kBambooWallBase = 352;              // 352..367 (NESW bitmask 0..15 golden bamboo walls)
inline constexpr int kBambooWallWindowEw = 368;          // Octagonal bamboo lattice window E-W
inline constexpr int kBambooWallWindowNs = 369;          // Octagonal bamboo lattice window N-S
inline constexpr int kBambooDoorEw = 370;                // Bamboo double door with fretwork transom E-W
inline constexpr int kBambooDoorNs = 371;                // Bamboo double door with fretwork transom N-S

inline constexpr int kCottageBed = 372;                  // Uncut 2x2 rustic wooden cottage bed (anchored at frontmost cell)
inline constexpr int kCottageStoveBack = 373;            // 2x1 earthen brick zaotai stove back half (1359)
inline constexpr int kCottageStoveFront = 374;           // 2x1 earthen brick zaotai stove front half (1360)
inline constexpr int kCottageWaterVat = 375;             // Glazed water vat with split-plank lid (1247)
inline constexpr int kCottageCabinetClosed = 376;        // Slatted dark-wood cabinet / closed chest (1233, 1246)
inline constexpr int kCottageCabinetOpen = 377;          // Slatted dark-wood cabinet open / flipped (1234)
inline constexpr int kStoneGoTable = 378;                // Carved granite Go table on (15,29) beside Su Xinghe
inline constexpr int kStoneStool = 379;                  // Carved granite garden drum stool (1742..1744)
inline constexpr int kSuXinghe = 380;                    // 2x HiDPI Su Xinghe seated playing Go (event 3170)
inline constexpr int kCeladonBambooVase = 381;           // Celadon vase with bamboo sprig (deco 2441)

inline constexpr int kBronzeCauldron = 384;              // Shaolin 3-legged bronze temple incense cauldron
inline constexpr int kTreeGinkgo = 385;                  // Golden autumn ginkgo tree
inline constexpr int kTreeGinkgoFlip = 386;              // Golden autumn ginkgo tree (flipped)
inline constexpr int kWarBanner = 387;                   // Crimson-and-gold martial arts tournament war banner
inline constexpr int kWarBannerFlip = 388;               // War banner (flipped)
inline constexpr int kTrainingDummy = 389;               // Wooden murenzhuang martial arts training dummy
inline constexpr int kPaperWhiteWallSide = 400;
inline constexpr int kPaperWhiteWallCap = 401;
inline constexpr int kPaperShaolinWallSide = 402;
inline constexpr int kPaperShaolinWallCap = 403;
inline constexpr int kPaperTerracottaWallSide = 404;
inline constexpr int kPaperTerracottaWallCap = 405;
inline constexpr int kPaperStoneHallWallSide = 406;
inline constexpr int kPaperStoneHallWallCap = 407;
inline constexpr int kPaperWoodFenceSide = 408;
inline constexpr int kPaperWoodFenceCap = 409;
inline constexpr int kPaperShaolinPlaque = 410;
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
inline constexpr int kPaperCaveCliffSide = 48;    // Paper 2.5D basalt cliff side elevation
inline constexpr int kPaperCaveCap = 49;          // Paper 2.5D obsidian rock top cap
inline constexpr int kSanctumBasalt = 50;        // Four adjacent faces shared by Classic and Paper
}    // namespace CaveKitSprite

namespace RiversideKitSprite
{
inline constexpr int kGroundRiverBase = 0;    // 0..15 (4x4 periodic deep water)
inline constexpr int kGroundFordBase = 16;    // 16..31 (4x4 periodic submerged gravel)
inline constexpr int kGroundBlendBase = 32;   // Add the row-major battlefield cell index.
inline constexpr int kPaperRailBase = 4128;   // Add the NESW connection mask (2, 8, or 10).
inline constexpr float kPaperRailHeight = 52.0f;
inline constexpr int kShorePropBase = 4144;   // Cattails, driftwood, mooring stake, and seed grass.
inline constexpr int kWaterMotionBase = 4160; // Add 16 * wet-corner mask (NW/NE/SE/SW) + periodic phase.
inline constexpr int kWaterMotionEnd = kWaterMotionBase + 16 * 16;
}    // namespace RiversideKitSprite

namespace ChessHubKitSprite
{
inline constexpr int kNeigongStele = 0;       // Carved martial-arts inscription stele & incense censer
inline constexpr int kForgeAnvil = 1;         // Outdoor blacksmith forge hearth, anvil & sword rack
inline constexpr int kDivineStall = 2;        // Ornate rosewood treasure display table & lantern
inline constexpr int kMilestoneDrumStand = 3; // Grand war drum with twin crimson-gold silk banners
inline constexpr int kRiversideBoat = 4;      // Jiangnan arched-canopy ferry boat
inline constexpr int kSectGongStand = 5;      // Vermilion martial tournament bronze gong stand
inline constexpr int kSnowCampfire = 6;       // Alpine stone-ringed outpost campfire & kettle
inline constexpr int kSanctumAltar = 7;       // Ancient obsidian sanctum ritual fire brazier-altar
inline constexpr int kPeachTree = 8;
inline constexpr int kPalePeachTree = 9;
inline constexpr int kMoonGate = 10;
inline constexpr int kGardenLamp = 11;
inline constexpr int kArmillary = 12;
inline constexpr int kStarPillar = 13;
inline constexpr int kMoonPine = 14;
inline constexpr int kStarLamp = 15;
inline constexpr int kRiverbankBlendBase = 16; // 16..39 (3 rows y=23..25 x 8 cols seamless meandering bank)
inline constexpr int kRiverbankBlendRows = 3;
inline constexpr int kRiverbankBlendCols = 8;
inline constexpr int kPeachPaving = 40;     // 4x4 periodic garden stone
inline constexpr int kStarPaving = 56;      // 4x4 periodic midnight slate
inline constexpr int kStarChart = 72;       // One 8x8 inlay registered to the slate
inline constexpr int kBeacon = 136;         // Small lantern, also cropped for cave brackets
}    // namespace ChessHubKitSprite

struct BiomeKitSpriteRef
{
    BiomeKitPack pack = BiomeKitPack::None;
    int spriteId = -1;

    bool valid() const { return pack != BiomeKitPack::None && spriteId >= 0; }
    bool operator==(const BiomeKitSpriteRef&) const = default;
};

inline constexpr BiomeKitSpriteRef kMountedBeacon{BiomeKitPack::ChessHubs, ChessHubKitSprite::kBeacon};

inline bool isPalaceLamp(BiomeKitSpriteRef ref)
{
    return ref.pack == BiomeKitPack::PalaceEstate && (ref.spriteId == PalaceKitSprite::kLantern
        || ref.spriteId == PalaceKitSprite::kFloorLamp || ref.spriteId == PalaceKitSprite::kBrazier);
}

inline bool isLuminousKitProp(BiomeKitSpriteRef ref)
{
    using namespace ChessHubKitSprite;
    return ref.pack == BiomeKitPack::ChessHubs && (ref.spriteId == kGardenLamp || ref.spriteId == kStarLamp
        || ref.spriteId == kArmillary || ref.spriteId == kStarPillar || ref.spriteId == kBeacon);
}

BiomeKitSpriteRef remapPeriodicBiomeKitGround(BiomeKitSpriteRef ref, int tx, int ty);

struct BiomeKitCellLayers
{
    BiomeKitSpriteRef ground;
    BiomeKitSpriteRef groundOverlay;
    BiomeKitSpriteRef groundSecondaryOverlay;
    BiomeKitSpriteRef foregroundPrimary;
    BiomeKitSpriteRef foregroundSecondary;
    BiomeKitSpriteRef paperRail;
    BiomeKitSpriteRef paperWallSide;
    BiomeKitSpriteRef paperWallCap;
    BiomeKitSpriteRef paperWallCapProp;
    BiomeKitSpriteRef paperWallEastOverlay;
    float paperWallHeight = 0.0f;
    std::uint8_t caveLightEdge{}; // 1 (+x) or 2 (+y), matching the mounted light's spill.
    std::int8_t caveLightOffset{}; // Along the oriented face, -1 and +1 carry just the outer glow.
    BiomeKitSpriteRef decoration;
    bool occupied = false;
};

struct BiomeKitScenePlan
{
    static constexpr int kGridSize = 64;
    static constexpr int kCellCount = kGridSize * kGridSize;

    std::vector<BiomeKitPack> requiredPacks;
    std::vector<BiomeKitCellLayers> cells;
    struct GroundAnimation
    {
        Point cell;
        BiomeKitSpriteRef sprite;
    };
    std::vector<GroundAnimation> groundAnimations;

    // These sit on existing structures, never in a walkable cell. Both cameras and the
    // lighting pass share this placement, including the direction into the open floor.
    struct MountedLight
    {
        Point cell;
        Point spill;
    };
    std::vector<MountedLight> mountedLights;
    BiomeKitSpriteRef mountedLightSprite = kMountedBeacon;
    std::vector<Point> caveChambers; // Clear floor below skylights or dripping water.

    const BiomeKitCellLayers& at(int x, int y) const;
    BiomeKitCellLayers& at(int x, int y);
    BiomeKitSpriteRef extendedGround(int x, int y) const;
};

// Battlefields rendered via 2x HiDPI modular biome kits instead of classic smap sprites.
bool hasBiomeKitBattlefield(int battlefieldId);
bool hasBiomeKitBattlefield(const ChessBattlefieldDefinition& battlefield);
std::vector<BiomeKitPack> requiredBiomeKitPacksForBattlefield(int battlefieldId);
std::vector<BiomeKitPack> requiredBiomeKitPacksForBattlefield(const ChessBattlefieldDefinition& battlefield);
std::optional<BiomeKitScenePlan> resolveBattlefieldBiomeKit(
    const ChessBattlefieldDefinition& battlefield,
    BiomeThemeOverride theme = BiomeThemeOverride::None);

// Main-mod subscenes (e.g. SubMap 53 Leigu Bamboo Hermitage) rendered via 2x HiDPI modular biome kits.
bool hasBiomeKitSubMap(int submapId);
std::vector<BiomeKitPack> requiredBiomeKitPacksForSubMap(int submapId);
std::optional<BiomeKitScenePlan> resolveSubMapBiomeKit(
    int submapId,
    std::span<const std::int16_t> earthLayer,
    std::span<const std::int16_t> buildingLayer,
    std::span<const std::int16_t> decorationLayer);
BiomeKitSpriteRef resolveSubMapEventBiomeKitSprite(int submapId, int eventPicTile);

}    // namespace KysChess

#endif // KYS_SRC_BIOME_KIT_H
