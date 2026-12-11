#include "ChessSubSceneCatalog.h"

#include <algorithm>
#include <array>
#include <cassert>

namespace KysChess
{
namespace
{

constexpr int kGrid = BiomeKitScenePlan::kGridSize;

void addRequiredPack(std::vector<BiomeKitPack>& packs, BiomeKitPack pack)
{
    if (pack != BiomeKitPack::None && !std::ranges::contains(packs, pack))
    {
        packs.push_back(pack);
    }
}

void placeProp(
    BiomeKitScenePlan& plan,
    Point cell,
    BiomeKitSpriteRef sprite,
    bool occupy = true)
{
    if (cell.x < 0 || cell.x >= kGrid || cell.y < 0 || cell.y >= kGrid || !sprite.valid())
    {
        return;
    }
    addRequiredPack(plan.requiredPacks, sprite.pack);
    auto& slot = plan.at(cell.x, cell.y);
    slot.foregroundPrimary = sprite;
    if (occupy)
    {
        slot.occupied = true;
    }
}

void placeGroundDecal(
    BiomeKitScenePlan& plan,
    Point cell,
    BiomeKitSpriteRef sprite)
{
    if (cell.x < 0 || cell.x >= kGrid || cell.y < 0 || cell.y >= kGrid || !sprite.valid())
    {
        return;
    }
    addRequiredPack(plan.requiredPacks, sprite.pack);
    plan.at(cell.x, cell.y).groundSecondaryOverlay = sprite;
}

// Match SubMap 53's exact Go-table sprite anchor geometry:
// kSuXinghe sits at hostPos = (hx, hy) facing left onto kStoneGoTable anchored at (hx - 1, hy + 1),
// while (hx, hy + 1) and (hx - 1, hy) hold carved stone guest stools around the board.
void placeHostGoCamp(BiomeKitScenePlan& plan, Point hostPos)
{
    placeProp(plan, hostPos, { BiomeKitPack::MountainSect, SectKitSprite::kSuXinghe }, true);
    placeProp(plan, { hostPos.x - 1, hostPos.y + 1 }, { BiomeKitPack::MountainSect, SectKitSprite::kStoneGoTable }, true);
    placeProp(plan, { hostPos.x, hostPos.y + 1 }, { BiomeKitPack::MountainSect, SectKitSprite::kStoneStool }, true);
    placeProp(plan, { hostPos.x - 1, hostPos.y }, { BiomeKitPack::MountainSect, SectKitSprite::kStoneStool }, true);
}

void fillRectGround(
    BiomeKitScenePlan& plan,
    int x0, int y0, int x1, int y1,
    BiomeKitPack pack, int baseSprite)
{
    addRequiredPack(plan.requiredPacks, pack);
    for (int y = std::max(0, y0); y <= std::min(kGrid - 1, y1); ++y)
    {
        for (int x = std::max(0, x0); x <= std::min(kGrid - 1, x1); ++x)
        {
            const int periodic = (x & 3) + (y & 3) * 4;
            plan.at(x, y).ground = { pack, baseSprite + periodic };
        }
    }
}

void fillCrimsonCarpetWithBorder(
    BiomeKitScenePlan& plan,
    int x0, int y0, int x1, int y1)
{
    addRequiredPack(plan.requiredPacks, BiomeKitPack::PalaceEstate);
    for (int y = std::max(0, y0); y <= std::min(kGrid - 1, y1); ++y)
    {
        for (int x = std::max(0, x0); x <= std::min(kGrid - 1, x1); ++x)
        {
            int borderMask = 0;
            if (y == y0) borderMask |= 1;    // N
            if (x == x1) borderMask |= 2;    // E
            if (y == y1) borderMask |= 4;    // S
            if (x == x0) borderMask |= 8;    // W
            const int periodic = (x & 3) + (y & 3) * 4;
            plan.at(x, y).ground = {
                BiomeKitPack::PalaceEstate,
                borderMask == 0
                    ? (PalaceKitSprite::kGroundCarpetBase + periodic)
                    : (PalaceKitSprite::kGroundCarpetBorderBase + (borderMask - 1)),
            };
        }
    }
}

void applyPalaceTerraceCurb(
    BiomeKitScenePlan& plan,
    int x0, int y0, int x1, int y1)
{
    addRequiredPack(plan.requiredPacks, BiomeKitPack::PalaceEstate);
    for (int y = std::max(0, y0); y <= std::min(kGrid - 1, y1); ++y)
    {
        for (int x = std::max(0, x0); x <= std::min(kGrid - 1, x1); ++x)
        {
            int curbMask = 0;
            if (y == y0) curbMask |= 1;    // N
            if (x == x1) curbMask |= 2;    // E
            if (y == y1) curbMask |= 4;    // S
            if (x == x0) curbMask |= 8;    // W
            if (curbMask != 0)
            {
                plan.at(x, y).groundOverlay = {
                    BiomeKitPack::PalaceEstate,
                    PalaceKitSprite::kCurbBase + (curbMask - 1),
                };
            }
        }
    }
}

void buildAutotiledWallRing(
    BiomeKitScenePlan& plan,
    int x0, int y0, int x1, int y1,
    int southGateMinX, int southGateMaxX,
    BiomeKitPack pack, int wallBase,
    int northGateMinX = -1, int northGateMaxX = -1)
{
    addRequiredPack(plan.requiredPacks, pack);
    auto isWall = [&](int x, int y) -> bool
    {
        if (x < x0 || x > x1 || y < y0 || y > y1) return false;
        const bool onBorder = (x == x0 || x == x1 || y == y0 || y == y1);
        if (!onBorder) return false;
        if (y == y1 && x >= southGateMinX && x <= southGateMaxX) return false;
        if (northGateMinX >= 0 && y == y0 && x >= northGateMinX && x <= northGateMaxX) return false;
        return true;
    };
    for (int y = y0; y <= y1; ++y)
    {
        for (int x = x0; x <= x1; ++x)
        {
            if (!isWall(x, y)) continue;
            int mask = 0;
            if (isWall(x, y - 1)) mask |= 1;    // N
            if (isWall(x + 1, y)) mask |= 2;    // E
            if (isWall(x, y + 1)) mask |= 4;    // S
            if (isWall(x - 1, y)) mask |= 8;    // W
            auto& cell = plan.at(x, y);
            cell.foregroundPrimary = { pack, wallBase + mask };
            cell.occupied = true;
        }
    }
}

// Frame the exterior of a courtyard with a natural treeline strictly on soil/grass/snow
// (never on water, stone, or blocking the south approach).
void scatterPerimeterGrove(
    BiomeKitScenePlan& plan,
    int innerX0, int innerY0, int innerX1, int innerY1,
    std::span<const BiomeKitSpriteRef> palette,
    int minAllowedY = 4)
{
    assert(!palette.empty());
    for (int y = std::max(minAllowedY, innerY0 - 6); y <= innerY1 + 7; y += 2)
    {
        for (int x = innerX0 - 6; x <= innerX1 + 6; x += 2)
        {
            if (x >= innerX0 - 2 && x <= innerX1 + 2 && y >= innerY0 - 2 && y <= innerY1 + 2)
            {
                continue;
            }
            if (y > innerY1 && x >= 28 && x <= 36)
            {
                continue;
            }
            const int jitterX = ((x * 7 + y * 13) % 3) - 1;
            const int jitterY = ((x * 11 + y * 5) % 3) - 1;
            const int px = x + jitterX;
            const int py = y + jitterY;
            if (px < 4 || px >= kGrid - 4 || py < minAllowedY || py >= kGrid - 4) continue;
            if (px >= innerX0 - 1 && px <= innerX1 + 1 && py >= innerY0 - 1 && py <= innerY1 + 2) continue;
            if (py > innerY1 && px >= 28 && px <= 36) continue;
            if (plan.at(px, py).occupied) continue;
            // Never place trees on river water, riverbank blend, or stone tiles.
            if (plan.at(px, py).ground.pack == BiomeKitPack::Riverside
                || plan.at(px, py).ground.pack == BiomeKitPack::ChessHubs) continue;
            if (((px * 17 + py * 29) % 5) == 0) continue;
            const auto sprite = palette[static_cast<std::size_t>((px * 5 + py * 9) % palette.size())];
            placeProp(plan, { px, py }, sprite, true);
        }
    }
}

const std::array<ChessHubSceneLayout, 6> kHubLayouts{{
    {
        .submapId = 53,
        .theme = ChessStageThemeId::LeiguSpring,
        .name = "擂鼓竹廬",
        .spawnPos = { 21, 54 },
        .hostPos = { 16, 28 },
        .rewardAnchor = { 19, 29 },
        .milestoneLeftAnchor = { 14, 31 },
        .milestoneRightAnchor = { 20, 31 },
        .walkableMin = { 1, 1 },
        .walkableMax = { 62, 62 },
    },
    {
        .submapId = 1001,
        .theme = ChessStageThemeId::JiangnanRiverside,
        .name = "蘆灣渡口",
        .spawnPos = { 31, 33 },
        .hostPos = { 32, 30 },
        .rewardAnchor = { 36, 31 },
        .milestoneLeftAnchor = { 27, 34 },
        .milestoneRightAnchor = { 36, 34 },
        .walkableMin = { 26, 25 },
        .walkableMax = { 38, 37 },
    },
    {
        .submapId = 1002,
        .theme = ChessStageThemeId::SongshanAutumn,
        .name = "古剎石庭",
        .spawnPos = { 31, 33 },
        .hostPos = { 32, 30 },
        .rewardAnchor = { 36, 31 },
        .milestoneLeftAnchor = { 27, 34 },
        .milestoneRightAnchor = { 36, 34 },
        .walkableMin = { 26, 25 },
        .walkableMax = { 38, 37 },
    },
    {
        .submapId = 1003,
        .theme = ChessStageThemeId::SnowPeak,
        .name = "孤峰雪驛",
        .spawnPos = { 31, 33 },
        .hostPos = { 32, 30 },
        .rewardAnchor = { 36, 31 },
        .milestoneLeftAnchor = { 27, 34 },
        .milestoneRightAnchor = { 36, 34 },
        .walkableMin = { 26, 26 },
        .walkableMax = { 38, 37 },
    },
    {
        .submapId = 1004,
        .theme = ChessStageThemeId::PalaceFinale,
        .name = "紫禁金台",
        .spawnPos = { 31, 33 },
        .hostPos = { 32, 30 },
        .rewardAnchor = { 36, 31 },
        .milestoneLeftAnchor = { 27, 34 },
        .milestoneRightAnchor = { 36, 34 },
        .walkableMin = { 26, 25 },
        .walkableMax = { 38, 38 },
    },
    {
        .submapId = 1005,
        .theme = ChessStageThemeId::SanctumGauntlet,
        .name = "幽谷聖堂",
        .spawnPos = { 31, 33 },
        .hostPos = { 32, 30 },
        .rewardAnchor = { 36, 31 },
        .milestoneLeftAnchor = { 27, 34 },
        .milestoneRightAnchor = { 36, 34 },
        .walkableMin = { 26, 25 },
        .walkableMax = { 38, 43 },
    },
}};

}    // namespace

bool isChessHubSubMap(int submapId)
{
    return findChessHubScene(submapId) != nullptr;
}

bool isCustomChessHubSubMap(int submapId)
{
    return submapId != 53 && findChessHubScene(submapId) != nullptr;
}

const ChessHubSceneLayout* findChessHubScene(int submapId)
{
    const auto found = std::ranges::find(kHubLayouts, submapId, &ChessHubSceneLayout::submapId);
    return found == kHubLayouts.end() ? nullptr : &*found;
}

BiomeKitScenePlan buildCustomChessHubPlan(int submapId)
{
    const auto* layout = findChessHubScene(submapId);
    assert(layout && isCustomChessHubSubMap(submapId));

    BiomeKitScenePlan plan;
    plan.cells.assign(BiomeKitScenePlan::kCellCount, BiomeKitCellLayers{});

    switch (layout->theme)
    {
    case ChessStageThemeId::JiangnanRiverside:
    {
        // Lush sunlit meadow meeting a calm meandering jade river along the north bank.
        fillRectGround(plan, 0, 0, kGrid - 1, kGrid - 1, BiomeKitPack::SharedNature, NatureKitSprite::kGroundGrassBase);
        fillRectGround(plan, 0, 0, kGrid - 1, 22, BiomeKitPack::Riverside, RiversideKitSprite::kGroundRiverBase);
        for (int y = 0; y <= 22; ++y)
        {
            const int shimmerMask = (y <= 21) ? 15 : 3;
            for (int x = 0; x < kGrid; ++x)
            {
                plan.at(x, y).occupied = true;
                const int periodic = (x % 4) + (y % 4) * 4;
                plan.groundAnimations.push_back({ { x, y },
                    { BiomeKitPack::Riverside, RiversideKitSprite::kWaterMotionBase + 16 * shimmerMask + periodic } });
            }
        }
        // Seamless 3-row meandering riverbank transition (water -> shallow turquoise -> damp earth -> meadow grass).
        for (int row = 0; row < ChessHubKitSprite::kRiverbankBlendRows; ++row)
        {
            const int y = 23 + row;
            for (int x = 0; x < kGrid; ++x)
            {
                auto& cell = plan.at(x, y);
                cell.ground = {
                    BiomeKitPack::ChessHubs,
                    ChessHubKitSprite::kRiverbankBlendBase
                        + row * ChessHubKitSprite::kRiverbankBlendCols
                        + (x % ChessHubKitSprite::kRiverbankBlendCols),
                };
                if (row < 2)
                {
                    cell.occupied = true;
                }
            }
        }

        // Cozy fenced lakeside clearing paved with warm packed earth that blends organically into grass.
        fillRectGround(plan, 26, 27, 38, 37, BiomeKitPack::SharedNature, NatureKitSprite::kGroundDirtBase);
        auto isDirtCell = [](int tx, int ty) {
            return tx >= 26 && tx <= 38 && ty >= 27 && ty <= 37;
        };
        auto soilBlob = [&](int blobBase, int altBase, int x, int y, int selfVal) -> BiomeKitSpriteRef {
            auto s = [&](int tx, int ty) -> int { return isDirtCell(tx, ty) ? 1 : 0; };
            auto q = [&](int raw) -> int {
                const int v = (selfVal == 0) ? (raw - 1) : (3 - raw);
                return v > 0 ? v : 0;
            };
            const int n = s(x, y - 1), e = s(x + 1, y), so = s(x, y + 1), w = s(x - 1, y);
            const int ne = s(x + 1, y - 1), se = s(x + 1, y + 1), sw = s(x - 1, y + 1), nw = s(x - 1, y - 1);
            const int code = q(selfVal + n + w + nw) + q(selfVal + n + e + ne) * 3
                + q(selfVal + so + e + se) * 9 + q(selfVal + so + w + sw) * 27;
            if (code == 0) return {};
            if (code == 4 && ((x + y) & 1) != 0) return { BiomeKitPack::SharedNature, altBase + 0 };
            if (code == 12 && ((x + 1 + y) & 1) != 0) return { BiomeKitPack::SharedNature, altBase + 1 };
            if (code == 36 && ((x + y + 1) & 1) != 0) return { BiomeKitPack::SharedNature, altBase + 2 };
            if (code == 28 && ((x + y) & 1) != 0) return { BiomeKitPack::SharedNature, altBase + 3 };
            return { BiomeKitPack::SharedNature, blobBase + (code - 1) };
        };
        for (int y = 26; y <= 38; ++y)
        {
            for (int x = 25; x <= 39; ++x)
            {
                if (isDirtCell(x, y))
                {
                    plan.at(x, y).groundOverlay = soilBlob(
                        NatureKitSprite::kGrassOnEarthBlobBase, NatureKitSprite::kGrassOnEarthStraightAltBase, x, y, 1);
                }
                else
                {
                    plan.at(x, y).groundOverlay = soilBlob(
                        NatureKitSprite::kDirtOnGrassBlobBase, NatureKitSprite::kDirtOnGrassStraightAltBase, x, y, 0);
                }
            }
        }
        buildAutotiledWallRing(plan, 25, 26, 39, 38, 30, 34,
            BiomeKitPack::MountainSect, SectKitSprite::kWoodFenceBase, 30, 34);

        // Moored Jiangnan arched-canopy ferry boat floating gently off the curved riverbank.
        placeProp(plan, { 31, 23 }, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kRiversideBoat }, true);

        // Natural shoreline reeds, cattails, and mooring stakes along the damp waterline (clear of the boat).
        for (int x : { 20, 22, 24, 26, 28, 35, 37, 39, 41, 43 })
        {
            placeProp(plan, { x, 24 }, { BiomeKitPack::Riverside, RiversideKitSprite::kShorePropBase + (x % 4) }, true);
        }
        // Subtle stepping-stone decals inside the packed-earth clearing and wildflower tufts on the outer lawn.
        for (Point pt : std::array<Point, 4>{{ { 31, 35 }, { 32, 36 }, { 28, 31 }, { 34, 35 } }})
        {
            placeGroundDecal(plan, pt, { BiomeKitPack::SharedNature, NatureKitSprite::kDecalSteppingStones });
        }
        for (Point pt : std::array<Point, 4>{{ { 22, 30 }, { 23, 35 }, { 41, 30 }, { 42, 35 } }})
        {
            placeProp(plan, pt, { BiomeKitPack::SharedNature, NatureKitSprite::kWildflowers }, false);
        }

        // Symmetrical lakeside & entrance lanterns strictly inside the fence perimeter.
        placeProp(plan, { 29, 27 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 35, 27 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 29, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 35, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);

        // Lush riverside bamboo & broadleaf groves strictly on the landward grass meadow (y >= 28).
        static constexpr std::array<BiomeKitSpriteRef, 4> kRiverTrees{{
            { BiomeKitPack::MountainSect, SectKitSprite::kTreeBroadleaf },
            { BiomeKitPack::MountainSect, SectKitSprite::kTreeBroadleafFlip },
            { BiomeKitPack::SharedNature, NatureKitSprite::kTreeBamboo },
            { BiomeKitPack::SharedNature, NatureKitSprite::kTreeCypress },
        }};
        scatterPerimeterGrove(plan, 25, 26, 39, 38, kRiverTrees, 28);
        placeHostGoCamp(plan, layout->hostPos);
        break;
    }
    case ChessStageThemeId::SongshanAutumn:
    {
        fillRectGround(plan, 0, 0, kGrid - 1, kGrid - 1, BiomeKitPack::MountainSect, SectKitSprite::kGroundLoamBase);
        // Unified warm temple flagstones inside the vermilion monastery walls.
        fillRectGround(plan, 25, 24, 39, 38, BiomeKitPack::MountainSect, SectKitSprite::kGroundTempleStoneBase);
        buildAutotiledWallRing(plan, 25, 24, 39, 38, 30, 34,
            BiomeKitPack::MountainSect, SectKitSprite::kShaolinWallBase);

        // Scattered autumn fallen leaves inside the courtyard corners.
        for (Point pt : std::array<Point, 6>{{
            { 27, 27 }, { 37, 27 }, { 26, 35 }, { 37, 35 }, { 29, 36 }, { 35, 36 } }})
        {
            placeGroundDecal(plan, pt, { BiomeKitPack::SharedNature, NatureKitSprite::kDecalFallenLeaves });
        }

        // All martial courtyard landmarks placed cleanly inside the vermilion walls.
        placeProp(plan, { 32, 26 }, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kSectGongStand }, true);
        placeProp(plan, { 28, 26 }, { BiomeKitPack::MountainSect, SectKitSprite::kBronzeCauldron }, true);
        placeProp(plan, { 36, 26 }, { BiomeKitPack::MountainSect, SectKitSprite::kTrainingDummy }, true);
        placeProp(plan, { 29, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 35, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);

        // Cohesive golden autumn ginkgo & crimson maple forest surrounding the monastery.
        static constexpr std::array<BiomeKitSpriteRef, 3> kAutumnTrees{{
            { BiomeKitPack::MountainSect, SectKitSprite::kTreeGinkgo },
            { BiomeKitPack::MountainSect, SectKitSprite::kTreeGinkgoFlip },
            { BiomeKitPack::SharedNature, NatureKitSprite::kTreeMaple },
        }};
        scatterPerimeterGrove(plan, 25, 24, 39, 38, kAutumnTrees);
        placeHostGoCamp(plan, layout->hostPos);
        break;
    }
    case ChessStageThemeId::SnowPeak:
    {
        fillRectGround(plan, 0, 0, kGrid - 1, kGrid - 1, BiomeKitPack::SnowMountain, SnowKitSprite::kGroundSnowBase);
        // Raised cedar-plank Go platform inside the snow-covered palisade yard,
        // leaving snow ground around the perimeter so the snow-ringed campfire rests naturally on snow.
        fillRectGround(plan, 29, 28, 36, 35, BiomeKitPack::MountainSect, SectKitSprite::kGroundWoodPlankBase);
        buildAutotiledWallRing(plan, 25, 25, 39, 38, 30, 34,
            BiomeKitPack::MountainSect, SectKitSprite::kWoodFenceBase);

        // Crackling alpine campfire on the snowy west side of the deck, cleanly clear of the corner lanterns.
        placeProp(plan, { 27, 29 }, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kSnowCampfire }, true);
        placeProp(plan, { 26, 26 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 38, 26 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 29, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);
        placeProp(plan, { 35, 37 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern }, true);

        // Dense alpine spruce, snow-pine, hemlock, and frosted boulders outside the outpost.
        static constexpr std::array<BiomeKitSpriteRef, 5> kSnowForest{{
            { BiomeKitPack::SnowMountain, SnowKitSprite::kTreeSpruce },
            { BiomeKitPack::SnowMountain, SnowKitSprite::kTreeSnowPine },
            { BiomeKitPack::SnowMountain, SnowKitSprite::kTreeHemlock },
            { BiomeKitPack::SnowMountain, SnowKitSprite::kTreeSpruceFlip },
            { BiomeKitPack::SnowMountain, SnowKitSprite::kBoulderLarge },
        }};
        scatterPerimeterGrove(plan, 25, 25, 39, 38, kSnowForest);
        placeHostGoCamp(plan, layout->hostPos);
        break;
    }
    case ChessStageThemeId::PalaceFinale:
    {
        fillRectGround(plan, 0, 0, kGrid - 1, kGrid - 1, BiomeKitPack::PalaceEstate, PalaceKitSprite::kGroundCourtyardBase);
        // Elevated marble terrace with carved curbs and gold-bordered crimson ceremonial carpet.
        fillRectGround(plan, 25, 24, 39, 38, BiomeKitPack::PalaceEstate, PalaceKitSprite::kGroundTerraceBase);
        applyPalaceTerraceCurb(plan, 25, 24, 39, 38);
        fillCrimsonCarpetWithBorder(plan, 30, 26, 34, 38);
        buildAutotiledWallRing(plan, 25, 24, 39, 38, 30, 34,
            BiomeKitPack::PalaceEstate, PalaceKitSprite::kBalustradeBase);
        buildAutotiledWallRing(plan, 19, 18, 45, 44, 29, 35,
            BiomeKitPack::PalaceEstate, PalaceKitSprite::kExtWallBase);

        // Symmetrical bronze braziers inside the four terrace corners and outward-facing SW guardian lions at the gate.
        placeProp(plan, { 27, 26 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 37, 26 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 27, 36 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 37, 36 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 29, 39 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kStoneLionSw }, true);
        placeProp(plan, { 35, 39 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kStoneLionSw }, true);

        // Curated courtyard pines/maples cleanly inside the outer palace wall flanking the terrace.
        for (Point pt : std::array<Point, 6>{{
            { 21, 24 }, { 21, 31 }, { 21, 38 }, { 43, 24 }, { 43, 31 }, { 43, 38 } }})
        {
            placeProp(plan, pt,
                (pt.y == 31)
                    ? BiomeKitSpriteRef{ BiomeKitPack::SharedNature, NatureKitSprite::kTreeMaple }
                    : BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPineDwarf },
                true);
        }
        placeHostGoCamp(plan, layout->hostPos);
        break;
    }
    case ChessStageThemeId::SanctumGauntlet:
    {
        // Smooth dark volcanic basalt flagstones throughout the subterranean sanctum (no harsh cracked granite).
        fillRectGround(plan, 0, 0, kGrid - 1, kGrid - 1, BiomeKitPack::MountainCave, CaveKitSprite::kGroundCaveFloorBase);
        for (int y = 0; y < kGrid; ++y)
            for (int x = 0; x < kGrid; ++x)
                plan.at(x, y).occupied = true;

        // Subtle cool bluestone sanctuary dais beneath the Go table and altar.
        fillRectGround(plan, 29, 28, 35, 34, BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase);
        for (int y = 25; y <= 37; ++y)
            for (int x = 26; x <= 38; ++x)
                plan.at(x, y).occupied = false;

        // Keep south cave approach carved open.
        for (int y = 38; y <= 43; ++y)
            for (int x = 30; x <= 34; ++x)
                plan.at(x, y).occupied = false;

        buildAutotiledWallRing(plan, 25, 24, 39, 38, 30, 34,
            BiomeKitPack::MountainCave, CaveKitSprite::kCaveCliffBase);

        // Ancient carved obsidian fire altar at the north apex flanked by four glowing braziers clear of the cliffs.
        placeProp(plan, { 32, 26 }, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kSanctumAltar }, true);
        placeProp(plan, { 28, 27 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 35, 27 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 29, 35 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeProp(plan, { 35, 35 }, { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier }, true);
        placeHostGoCamp(plan, layout->hostPos);
        break;
    }
    case ChessStageThemeId::LeiguSpring:
        break;
    }

    return plan;
}

void applyChessHubOverlays(
    BiomeKitScenePlan& plan,
    int submapId,
    const ChessProgressionNode* nextNode,
    bool campaignComplete)
{
    const auto* layout = findChessHubScene(submapId);
    if (!layout || !nextNode || campaignComplete)
    {
        return;
    }

    bool hasEquipment = false;
    bool hasNeigong = false;
    bool hasDivineShop = false;
    for (const auto& reward : nextNode->rewards)
    {
        if (reward.kind == ChessProgressionRewardKind::Equipment
            || reward.kind == ChessProgressionRewardKind::TalentEquipment)
        {
            hasEquipment = true;
        }
        else if (reward.kind == ChessProgressionRewardKind::Neigong)
        {
            hasNeigong = true;
        }
        else if (reward.kind == ChessProgressionRewardKind::DivineWeaponShop)
        {
            hasDivineShop = true;
        }
    }

    // Bespoke outdoor wuxia reward stations (never indoor furniture).
    if (hasDivineShop)
    {
        placeProp(plan, layout->rewardAnchor, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kDivineStall }, true);
    }
    else if (hasEquipment)
    {
        placeProp(plan, layout->rewardAnchor, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kForgeAnvil }, true);
    }
    else if (hasNeigong)
    {
        placeProp(plan, layout->rewardAnchor, { BiomeKitPack::ChessHubs, ChessHubKitSprite::kNeigongStele }, true);
    }

    // Milestone / Finale martial war drum with banners & flanking banner strictly inside the hub.
    if (nextNode->isMilestone || nextNode->isFinal)
    {
        placeProp(plan, layout->milestoneLeftAnchor,
            { BiomeKitPack::ChessHubs, ChessHubKitSprite::kMilestoneDrumStand }, true);
        placeProp(plan, layout->milestoneRightAnchor,
            { BiomeKitPack::MountainSect, SectKitSprite::kWarBannerFlip }, true);
    }
}

}    // namespace KysChess
