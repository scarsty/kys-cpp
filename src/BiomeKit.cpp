#include "BiomeKit.h"

#include <cassert>

namespace KysChess
{

namespace
{

constexpr int kGrid = BiomeKitScenePlan::kGridSize;
constexpr int kCells = BiomeKitScenePlan::kCellCount;

enum class GroundKind : std::uint8_t
{
    None,
    Grass,
    Dirt,
    Courtyard,
    Terrace,
    Carpet,
};

enum class StructureKind : std::uint8_t
{
    None,
    InteriorWall,
    StoneBalustrade,
    InteriorDoorEw,
    InteriorDoorNs,
    ExteriorWall,
};

int idx(int x, int y)
{
    assert(x >= 0 && x < kGrid && y >= 0 && y < kGrid);
    return y * kGrid + x;
}

bool isDirtTile(int tile)
{
    switch (tile)
    {
    case 2:
    case 4:
    case 6:
    case 7:
    case 11:
    case 12:
    case 13:
    case 15:
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
    case 32:
    case 33:
    case 34:
        return true;
    default:
        return false;
    }
}

bool isInteriorWallTile(int tile)
{
    switch (tile)
    {
    case 902:
    case 905:
    case 908:
    case 912:
    case 915:
    case 919:
    case 921:
        return true;
    default:
        return false;
    }
}

bool isPillarTile(int tile)
{
    switch (tile)
    {
    case 976:
    case 977:
    case 978:
    case 979:
    case 982:
        return true;
    default:
        return false;
    }
}

bool isStoneBalustradeTile(int tile)
{
    return tile >= 1412 && tile <= 1426;
}

bool isInteriorStructural(StructureKind kind)
{
    return kind == StructureKind::InteriorWall
        || kind == StructureKind::InteriorDoorEw
        || kind == StructureKind::InteriorDoorNs;
}

void markFootprintOccupied(
    BiomeKitScenePlan& plan,
    std::array<bool, kCells>& claimed,
    int x0,
    int y0,
    int width,
    int height,
    BiomeKitSpriteRef replacement = {})
{
    for (int dy = 0; dy < height; ++dy)
    {
        for (int dx = 0; dx < width; ++dx)
        {
            const int x = x0 + dx;
            const int y = y0 + dy;
            if (x >= 0 && x < kGrid && y >= 0 && y < kGrid)
            {
                const int cell = idx(x, y);
                claimed[cell] = true;
                plan.cells[cell].occupied = true;
                if (replacement.valid())
                {
                    plan.cells[cell].classicReplacement = replacement;
                }
            }
        }
    }
}

}    // namespace

bool supportsFullMapEarthCanvas(int maxTextureSize, bool legacyBrowser)
{
    if (legacyBrowser)
    {
        return false;
    }
    return maxTextureSize <= 0
        || (maxTextureSize >= kFullMapEarthCanvasWidth && maxTextureSize >= kFullMapEarthCanvasHeight);
}

std::string_view biomeKitTextureGroup(BiomeKitPack pack)
{
    switch (pack)
    {
    case BiomeKitPack::PalaceEstate:
        return "kit-palace-estate";
    case BiomeKitPack::SharedNature:
        return "kit-shared-nature";
    case BiomeKitPack::None:
        return {};
    }
    return {};
}

const BiomeKitCellLayers& BiomeKitScenePlan::at(int x, int y) const
{
    return cells[idx(x, y)];
}

BiomeKitCellLayers& BiomeKitScenePlan::at(int x, int y)
{
    return cells[idx(x, y)];
}

bool hasBiomeKitBattlefield(int battlefieldId)
{
    return battlefieldId == 23;
}

std::vector<BiomeKitPack> requiredBiomeKitPacksForBattlefield(int battlefieldId)
{
    if (battlefieldId == 23)
    {
        return { BiomeKitPack::PalaceEstate, BiomeKitPack::SharedNature };
    }
    return {};
}

std::optional<BiomeKitScenePlan> resolveBattlefieldBiomeKit(const ChessBattlefieldDefinition& battlefield)
{
    if (!hasBiomeKitBattlefield(battlefield.id))
    {
        return std::nullopt;
    }
    assert(battlefield.layers.size() >= static_cast<std::size_t>(kCells * 2));

    BiomeKitScenePlan plan;
    plan.requiredPacks = requiredBiomeKitPacksForBattlefield(battlefield.id);

    std::array<GroundKind, kCells> groundKind{};
    std::array<StructureKind, kCells> structKind{};
    std::array<bool, kCells> claimed{};

    auto earthTile = [&](int x, int y) -> int { return battlefield.layers[idx(x, y)] / 2; };
    auto bldgTile = [&](int x, int y) -> int { return battlefield.layers[kCells + idx(x, y)] / 2; };

    // 1. Classify semantic ground surfaces and architectural wall structures.
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            const int e = earthTile(x, y);
            if (e >= 579 && e <= 587)
            {
                groundKind[cell] = GroundKind::Carpet;
            }
            else if (e == 577 || e == 578)
            {
                groundKind[cell] = GroundKind::Terrace;
            }
            else if (e == 515 || e == 516)
            {
                groundKind[cell] = GroundKind::Courtyard;
            }
            else if (isDirtTile(e))
            {
                groundKind[cell] = GroundKind::Dirt;
            }
            else if (e > 0)
            {
                groundKind[cell] = GroundKind::Grass;
            }

            const int b = bldgTile(x, y);
            if (battlefield.layers[kCells + cell] > 0)
            {
                plan.cells[cell].occupied = true;
            }
            if (isInteriorWallTile(b))
            {
                structKind[cell] = StructureKind::InteriorWall;
            }
            else if (isStoneBalustradeTile(b))
            {
                structKind[cell] = StructureKind::StoneBalustrade;
            }
            else if (b == 1134)
            {
                structKind[cell] = StructureKind::InteriorDoorEw;
            }
            else if (b == 1137)
            {
                structKind[cell] = StructureKind::InteriorDoorNs;
            }
            else if (isPillarTile(b))
            {
                structKind[cell] = StructureKind::InteriorWall;
                plan.cells[cell].foregroundSecondary = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kPillar };
                claimed[cell] = true;
            }
        }
    }

    // Close missing outer 1-tile stone balustrade corner intersections using the immutable original grid.
    // A corner is closed only where two perpendicular straight balustrade runs of length >= 2 meet.
    const auto origStructKind = structKind;
    auto isOrigStone = [&](int cx, int cy) {
        return cx >= 0 && cx < kGrid && cy >= 0 && cy < kGrid
            && origStructKind[idx(cx, cy)] == StructureKind::StoneBalustrade;
    };
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            if (origStructKind[cell] != StructureKind::None || bldgTile(x, y) != 0)
            {
                continue;
            }
            const bool nRun = isOrigStone(x, y - 1) && isOrigStone(x, y - 2);
            const bool eRun = isOrigStone(x + 1, y) && isOrigStone(x + 2, y);
            const bool sRun = isOrigStone(x, y + 1) && isOrigStone(x, y + 2);
            const bool wRun = isOrigStone(x - 1, y) && isOrigStone(x - 2, y);
            if ((nRun && eRun) || (eRun && sRun) || (sRun && wRun) || (wRun && nRun))
            {
                structKind[cell] = StructureKind::StoneBalustrade;
                plan.cells[cell].occupied = true;
            }
        }
    }

    // 2. Resolve seamless 4x4 periodic ground tiles, carpet gold borders, terrace curbs, dirt edges, and stairs.
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            const int periodic = (x % 4) + (y % 4) * 4;
            switch (groundKind[cell])
            {
            case GroundKind::None:
                break;
            case GroundKind::Grass:
            {
                plan.cells[cell].ground = { BiomeKitPack::SharedNature, NatureKitSprite::kGroundGrassBase + periodic };
                int dirtMask = 0;
                if (y > 0 && groundKind[idx(x, y - 1)] == GroundKind::Dirt) dirtMask |= 1;
                if (x + 1 < kGrid && groundKind[idx(x + 1, y)] == GroundKind::Dirt) dirtMask |= 2;
                if (y + 1 < kGrid && groundKind[idx(x, y + 1)] == GroundKind::Dirt) dirtMask |= 4;
                if (x > 0 && groundKind[idx(x - 1, y)] == GroundKind::Dirt) dirtMask |= 8;
                if (dirtMask != 0)
                {
                    plan.cells[cell].groundOverlay = {
                        BiomeKitPack::SharedNature,
                        NatureKitSprite::kDirtTransitionBase + (dirtMask - 1),
                    };
                }
                break;
            }
            case GroundKind::Dirt:
                plan.cells[cell].ground = { BiomeKitPack::SharedNature, NatureKitSprite::kGroundDirtBase + periodic };
                break;
            case GroundKind::Courtyard:
                plan.cells[cell].ground = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kGroundCourtyardBase + periodic };
                break;
            case GroundKind::Terrace:
            {
                plan.cells[cell].ground = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kGroundTerraceBase + periodic };
                int curbMask = 0;
                auto isLower = [&](int nx, int ny) {
                    const GroundKind nk = groundKind[idx(nx, ny)];
                    return nk == GroundKind::Grass || nk == GroundKind::Dirt || nk == GroundKind::Courtyard;
                };
                if (y > 0 && isLower(x, y - 1)) curbMask |= 1;
                if (x + 1 < kGrid && isLower(x + 1, y)) curbMask |= 2;
                if (y + 1 < kGrid && isLower(x, y + 1)) curbMask |= 4;
                if (x > 0 && isLower(x - 1, y)) curbMask |= 8;
                if (curbMask != 0)
                {
                    plan.cells[cell].groundOverlay = {
                        BiomeKitPack::PalaceEstate,
                        PalaceKitSprite::kCurbBase + (curbMask - 1),
                    };
                }
                break;
            }
            case GroundKind::Carpet:
            {
                int borderMask = 0;
                if (y > 0 && groundKind[idx(x, y - 1)] != GroundKind::Carpet) borderMask |= 1;
                if (x + 1 < kGrid && groundKind[idx(x + 1, y)] != GroundKind::Carpet) borderMask |= 2;
                if (y + 1 < kGrid && groundKind[idx(x, y + 1)] != GroundKind::Carpet) borderMask |= 4;
                if (x > 0 && groundKind[idx(x - 1, y)] != GroundKind::Carpet) borderMask |= 8;
                plan.cells[cell].ground = {
                    BiomeKitPack::PalaceEstate,
                    borderMask == 0
                        ? (PalaceKitSprite::kGroundCarpetBase + periodic)
                        : (PalaceKitSprite::kGroundCarpetBorderBase + (borderMask - 1)),
                };
                break;
            }
            }

            if (bldgTile(x, y) == 1807)
            {
                constexpr BiomeKitSpriteRef kStairsRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kStairsE };
                plan.cells[cell].groundOverlay = kStairsRef;
                plan.cells[cell].classicReplacement = kStairsRef;
                claimed[cell] = true;
            }
        }
    }

    // 3. Resolve autotiled interior timber walls, doors, and solid 3D marble balustrades.
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            const StructureKind st = structKind[cell];
            if (st == StructureKind::InteriorWall)
            {
                int bm = 0;
                if (y > 0 && isInteriorStructural(structKind[idx(x, y - 1)])) bm |= 1;
                if (x + 1 < kGrid && isInteriorStructural(structKind[idx(x + 1, y)])) bm |= 2;
                if (y + 1 < kGrid && isInteriorStructural(structKind[idx(x, y + 1)])) bm |= 4;
                if (x > 0 && isInteriorStructural(structKind[idx(x - 1, y)])) bm |= 8;
                plan.cells[cell].foregroundPrimary = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kIntWallBase + bm };
            }
            else if (st == StructureKind::InteriorDoorEw)
            {
                plan.cells[cell].foregroundPrimary = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kIntDoorEw };
            }
            else if (st == StructureKind::InteriorDoorNs)
            {
                plan.cells[cell].foregroundPrimary = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kIntDoorNs };
            }
            else if (st == StructureKind::StoneBalustrade)
            {
                auto connectsBal = [&](int nx, int ny) {
                    const StructureKind nk = structKind[idx(nx, ny)];
                    return nk == StructureKind::StoneBalustrade || isInteriorStructural(nk);
                };
                int bm = 0;
                if (y > 0 && connectsBal(x, y - 1)) bm |= 1;
                if (x + 1 < kGrid && connectsBal(x + 1, y)) bm |= 2;
                if (y + 1 < kGrid && connectsBal(x, y + 1)) bm |= 4;
                if (x > 0 && connectsBal(x - 1, y)) bm |= 8;
                int spriteId = PalaceKitSprite::kBalustradeBase + bm;
                if (bm == 5 && (y % 2 != 0))
                {
                    spriteId = PalaceKitSprite::kBalustradeNsSpan;
                }
                else if (bm == 10 && (x % 2 != 0))
                {
                    spriteId = PalaceKitSprite::kBalustradeEwSpan;
                }
                plan.cells[cell].foregroundPrimary = { BiomeKitPack::PalaceEstate, spriteId };
            }
        }
    }

    // 4. Resolve cohesive multi-tile hero prefabs dynamically from classic anchor tiles.
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            const int b = bldgTile(x, y);
            switch (b)
            {
            case 1378:    // Imperial throne back (1x2)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kThroneBack };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x, y, 1, 1, ref);
                break;
            }
            case 1377:    // Imperial throne front (1x2)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kThroneFront };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x, y, 1, 1, ref);
                break;
            }
            case 1380:    // Royal red banquet table frontmost cell (2x2 uncut)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kBanquet2x2 };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x - 1, y - 1, 2, 2, ref);
                break;
            }
            case 1379:
            case 1381:
            case 1382:
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBanquet2x2 });
                break;
            case 1343:    // Marble-top dining table frontmost cell (2x2 uncut)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kMarbleTable2x2 };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x - 1, y - 1, 2, 2, ref);
                break;
            }
            case 1342:
            case 1344:
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::PalaceEstate, PalaceKitSprite::kMarbleTable2x2 });
                break;
            case 1287:    // Canopy bed aligned to y-wall (2x2 uncut, flipped)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kCanopyBed2x2Flip };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x - 1, y - 1, 2, 2, ref);
                break;
            }
            case 1286:
            case 1288:
            case 1289:
            case 1290:
            case 1291:
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::PalaceEstate, PalaceKitSprite::kCanopyBed2x2Flip });
                break;
            case 1238:    // Canopy bed aligned to x-wall (2x2 uncut)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kCanopyBed2x2 };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x - 1, y - 1, 2, 2, ref);
                break;
            }
            case 1235:
            case 1236:
            case 1237:
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::PalaceEstate, PalaceKitSprite::kCanopyBed2x2 });
                break;
            case 1447:    // Low study tea/Go table back (1x2)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kTeaTableBack };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x, y, 1, 1, ref);
                break;
            }
            case 1449:    // Low study tea/Go table front (1x2)
            {
                constexpr BiomeKitSpriteRef ref{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kTeaTableFront };
                plan.cells[cell].foregroundPrimary = ref;
                markFootprintOccupied(plan, claimed, x, y, 1, 1, ref);
                break;
            }
            case 1446:
            case 1448:
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::PalaceEstate, PalaceKitSprite::kTeaTableFront });
                break;
            case 1805:    // Stone Paifang gate archway pair along y (1805 above 1804), or standalone gate column
                if (y + 1 < kGrid && bldgTile(x, y + 1) == 1804 && !claimed[cell] && !claimed[idx(x, y + 1)])
                {
                    constexpr BiomeKitSpriteRef backRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaifangBack };
                    constexpr BiomeKitSpriteRef frontRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaifangFront };
                    plan.cells[cell].foregroundPrimary = backRef;
                    plan.cells[idx(x, y + 1)].foregroundPrimary = frontRef;
                    markFootprintOccupied(plan, claimed, x, y, 1, 1, backRef);
                    markFootprintOccupied(plan, claimed, x, y + 1, 1, 1, frontRef);
                }
                else if (!claimed[cell])
                {
                    constexpr BiomeKitSpriteRef pillarRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPillar };
                    plan.cells[cell].foregroundPrimary = pillarRef;
                    markFootprintOccupied(plan, claimed, x, y, 1, 1, pillarRef);
                }
                break;
            case 1804:
                if (!claimed[cell])
                {
                    constexpr BiomeKitSpriteRef pillarRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPillar };
                    plan.cells[cell].foregroundPrimary = pillarRef;
                    markFootprintOccupied(plan, claimed, x, y, 1, 1, pillarRef);
                }
                break;
            case 1390:
            case 1391:
                // Classic 3-cell stone mill -> single carved stone courtyard water basin at 1389.
                markFootprintOccupied(plan, claimed, x, y, 1, 1,
                    { BiomeKitPack::SharedNature, NatureKitSprite::kBoulderBasin });
                break;
            default:
                break;
            }
        }
    }

    // 5. Resolve 1x1 props, interior furniture, towering varied trees, meadow grass, and boulders.
    constexpr std::array<int, 4> kTreeSprites{
        NatureKitSprite::kTreePine,
        NatureKitSprite::kTreeCypress,
        NatureKitSprite::kTreeMaple,
        NatureKitSprite::kTreeBamboo,
    };

    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            const int cell = idx(x, y);
            if (claimed[cell] || structKind[cell] != StructureKind::None)
            {
                continue;
            }
            const int b = bldgTile(x, y);
            if (b <= 0)
            {
                continue;
            }

            BiomeKitSpriteRef ref;
            switch (b)
            {
            case 1396:
            case 1397:
            case 1399:
                ref = { BiomeKitPack::SharedNature, kTreeSprites[(x * 5 + y * 7) % 4] };
                break;
            case 1143:
            case 1152:
            case 1153:
            {
                const int h = (x * 17 + y * 31) % 11;
                if (h == 0)
                {
                    ref = { BiomeKitPack::SharedNature, NatureKitSprite::kWildflowers };
                }
                else if (h % 2 == 0)
                {
                    ref = { BiomeKitPack::SharedNature, NatureKitSprite::kTallGrass };
                }
                else
                {
                    ref = { BiomeKitPack::SharedNature, NatureKitSprite::kTallGrassFlip };
                }
                break;
            }
            case 1154:
            case 1155:
            case 1156:
            case 1157:
            case 1158:
            case 1159:
            case 1160:
                ref = {
                    BiomeKitPack::SharedNature,
                    ((x + y) % 2 == 0) ? NatureKitSprite::kWildflowers : NatureKitSprite::kWildflowersFlip,
                };
                break;
            case 1487:
            case 1488:
                ref = { BiomeKitPack::SharedNature, NatureKitSprite::kBoulderGrey };
                break;
            case 1491:
            case 1494:
            case 1389:
                ref = { BiomeKitPack::SharedNature, NatureKitSprite::kBoulderBasin };
                break;
            case 1806:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kStoneLionSe };
                break;
            case 1302:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kWarDrum };
                break;
            case 1292:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBrazier };
                break;
            case 1298:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kFloorLamp };
                break;
            case 1296:
            case 1472:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kLantern };
                break;
            case 1295:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBonsaiStand };
                break;
            case 1222:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kScreenSe };
                break;
            case 1454:
            case 1339:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kArmchairSe };
                break;
            case 1455:
            case 1300:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kArmchairSw };
                break;
            case 1338:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kStool };
                break;
            case 1202:
            case 1217:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBookshelfSe };
                break;
            case 1203:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kBookshelfSw };
                break;
            case 1225:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kWardrobeSe };
                break;
            case 1228:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kWardrobeSw };
                break;
            case 1255:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kDeskSe };
                break;
            case 1278:
                ref = { BiomeKitPack::PalaceEstate, PalaceKitSprite::kDeskSw };
                break;
            case 1281:
            case 1282:
            case 1307:
            case 1308:
            case 1309:
            case 1310:
            case 1311:
                ref = {
                    BiomeKitPack::PalaceEstate,
                    (b % 2 == 0) ? PalaceKitSprite::kWeaponRackSe : PalaceKitSprite::kWeaponRackSw,
                };
                break;
            default:
                break;
            }

            if (ref.valid())
            {
                plan.cells[cell].foregroundPrimary = ref;
                plan.cells[cell].occupied = true;
            }
        }
    }

    return plan;
}

}    // namespace KysChess
