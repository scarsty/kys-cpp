#include "ChessProceduralArenaGenerator.h"

#include "BattlefieldData.h"
#include "ChessRunRandom.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <queue>

namespace KysChess
{

namespace
{

constexpr int kGrid = ChessProceduralArenaGenerator::kGridSize;
constexpr int kCells = ChessProceduralArenaGenerator::kCellCount;

// Classic smap tile IDs matching Field 23 (Palace Courtyard) and Cave arenas.
// Stored as tileId * 2 in ChessBattlefieldDefinition::layers.
namespace PalaceTiles
{
constexpr int kGrass = 35;
constexpr int kFlagstone = 577;
constexpr int kCarpetCenter = 587;
constexpr int kCarpetEdgeN = 581;
constexpr int kCarpetEdgeS = 585;
constexpr int kCarpetEdgeW = 583;
constexpr int kCarpetEdgeE = 579;
constexpr int kCarpetCornerNW = 582;
constexpr int kCarpetCornerNE = 580;
constexpr int kCarpetCornerSW = 584;
constexpr int kCarpetCornerSE = 586;

constexpr int kWallLatticeNS = 915;
constexpr int kWallLatticeEW = 908;
constexpr int kWallJadeNS = 905;
constexpr int kWallJadeEW = 912;
constexpr int kRedPillar = 979;
constexpr int kBalustradeNS = 1414;
constexpr int kBalustradeEW = 1413;
constexpr int kBalustradeCorner = 1415;

constexpr int kPineTall = 1397;
constexpr int kPineMedium = 1396;
constexpr int kGrassTuft = 1143;
constexpr int kWildflowers = 1155;
constexpr int kWarDrum = 1302;
constexpr int kChairLeft = 1454;
constexpr int kChairRight = 1455;
constexpr int kBookshelfA = 1202;
constexpr int kBookshelfB = 1203;
constexpr int kWardrobe = 1225;
constexpr int kBonsai = 1295;
constexpr int kStoneLantern = 1298;
}    // namespace PalaceTiles

namespace CaveTiles
{
constexpr int kCaveFloorA = 515;
constexpr int kCaveFloorB = 73;
constexpr int kCaveWall = 1818;
constexpr int kCaveBoulder = 1487;
constexpr int kCaveRockSmall = 1488;
}    // namespace CaveTiles

struct GridRect
{
    int x0{};
    int y0{};
    int x1{};    // inclusive
    int y1{};    // inclusive

    bool contains(int x, int y) const
    {
        return x >= x0 && x <= x1 && y >= y0 && y <= y1;
    }

    int centerX() const { return (x0 + x1) / 2; }
    int centerY() const { return (y0 + y1) / 2; }
};

int cellIndex(int x, int y)
{
    assert(x >= 0 && x < kGrid && y >= 0 && y < kGrid);
    return y * kGrid + x;
}

bool inBounds(int x, int y)
{
    return x >= 0 && x < kGrid && y >= 0 && y < kGrid;
}

class ArenaBuilder
{
public:
    explicit ArenaBuilder(int battlefieldId, ChessBattlefieldBiomeArchetype archetype)
    {
        result_.battlefield.id = battlefieldId;
        result_.battlefield.biomeArchetype = archetype;
        result_.battlefield.layers.assign(kCells * 2, 0);
        result_.semanticGrid.assign(kCells, ProceduralCellRole::VoidExterior);
        result_.occupiedGrid.assign(kCells, 0);
    }

    void setEarth(int x, int y, int tileId)
    {
        result_.battlefield.layers[cellIndex(x, y)] = static_cast<std::int16_t>(tileId * 2);
    }

    void setBuilding(int x, int y, int tileId)
    {
        const int c = cellIndex(x, y);
        result_.battlefield.layers[kCells + c] = static_cast<std::int16_t>(tileId * 2);
        result_.occupiedGrid[c] = (tileId != 0) ? 1 : 0;
    }

    bool occupied(int x, int y) const
    {
        return result_.occupiedGrid[cellIndex(x, y)] != 0;
    }

    int building(int x, int y) const
    {
        if (!inBounds(x, y)) return 0;
        return result_.battlefield.layers[kCells + cellIndex(x, y)] / 2;
    }

    void setRole(int x, int y, ProceduralCellRole role)
    {
        result_.semanticGrid[cellIndex(x, y)] = role;
    }

    ProceduralCellRole role(int x, int y) const
    {
        if (!inBounds(x, y)) return ProceduralCellRole::VoidExterior;
        return result_.semanticGrid[cellIndex(x, y)];
    }

    bool canPlaceProp(int x, int y, int w, int h) const
    {
        for (int dy = 0; dy < h; ++dy)
        {
            for (int dx = 0; dx < w; ++dx)
            {
                const int cx = x + dx;
                const int cy = y + dy;
                if (!inBounds(cx, cy)) return false;
                if (building(cx, cy) != 0 || occupied(cx, cy)) return false;
                const auto r = role(cx, cy);
                if (r == ProceduralCellRole::CombatLane
                    || r == ProceduralCellRole::WallStructure
                    || r == ProceduralCellRole::PropFootprint)
                {
                    return false;
                }
            }
        }
        return true;
    }

    bool placeProp(int x, int y, int tileId, int w, int h, std::string roleTag)
    {
        if (!canPlaceProp(x, y, w, h)) return false;
        for (int dy = 0; dy < h; ++dy)
        {
            for (int dx = 0; dx < w; ++dx)
            {
                const int cx = x + dx;
                const int cy = y + dy;
                setRole(cx, cy, ProceduralCellRole::PropFootprint);
                result_.occupiedGrid[cellIndex(cx, cy)] = 1;
            }
        }
        setBuilding(x, y, tileId);
        result_.props.push_back({ tileId, x, y, w, h, std::move(roleTag) });
        return true;
    }

    ProceduralArenaResult& result() { return result_; }
    const ProceduralArenaResult& result() const { return result_; }

private:
    ProceduralArenaResult result_;
};

void carveLane(ArenaBuilder& b, Point from, Point to, int halfWidth, int floorTile)
{
    int x = from.x;
    int y = from.y;
    auto paint = [&](int cx, int cy)
    {
        for (int dy = -halfWidth; dy <= halfWidth; ++dy)
        {
            for (int dx = -halfWidth; dx <= halfWidth; ++dx)
            {
                const int nx = cx + dx;
                const int ny = cy + dy;
                if (!inBounds(nx, ny)) continue;
                b.setBuilding(nx, ny, 0);
                if (b.role(nx, ny) != ProceduralCellRole::MainHallCarpet)
                {
                    b.setEarth(nx, ny, floorTile);
                }
                b.setRole(nx, ny, ProceduralCellRole::CombatLane);
            }
        }
    };
    while (x != to.x)
    {
        paint(x, y);
        x += (to.x > x) ? 1 : -1;
    }
    while (y != to.y)
    {
        paint(x, y);
        y += (to.y > y) ? 1 : -1;
    }
    paint(to.x, to.y);
}

bool collectSpawnsInRect(
    const ArenaBuilder& b,
    const GridRect& rect,
    int desiredCount,
    bool preferRightToLeft,
    std::vector<Point>& out)
{
    out.clear();
    if (desiredCount <= 0)
    {
        return desiredCount == 0;
    }
    // Collect interior walkable cells not adjacent to props if possible, then relax if needed.
    auto tryCollect = [&](int minClearance)
    {
        for (int x = preferRightToLeft ? rect.x1 : rect.x0;
             preferRightToLeft ? (x >= rect.x0) : (x <= rect.x1);
             x += preferRightToLeft ? -1 : 1)
        {
            const int midY = rect.centerY();
            for (int offset = 0; offset <= (rect.y1 - rect.y0); ++offset)
            {
                // midY rounds down for even heights, so stepping +1 before -1 visits every row in [rect.y0, rect.y1].
                const int delta = (offset + 1) / 2;
                const int y = midY + ((offset % 2 == 1) ? delta : -delta);
                assert(y >= rect.y0 && y <= rect.y1);
                if (b.building(x, y) != 0 || b.occupied(x, y)) continue;
                const auto r = b.role(x, y);
                if (r != ProceduralCellRole::MainHallCarpet
                    && r != ProceduralCellRole::CourtyardWalkable
                    && r != ProceduralCellRole::CombatLane)
                {
                    continue;
                }
                bool clear = true;
                if (minClearance > 0)
                {
                    for (int dy = -minClearance; dy <= minClearance && clear; ++dy)
                    {
                        for (int dx = -minClearance; dx <= minClearance; ++dx)
                        {
                            if (b.building(x + dx, y + dy) != 0)
                            {
                                clear = false;
                                break;
                            }
                        }
                    }
                }
                if (!clear) continue;
                if (std::ranges::none_of(out, [&](const Point& p) { return p.x == x && p.y == y; }))
                {
                    out.push_back({ x, y });
                    if (static_cast<int>(out.size()) == desiredCount) return;
                }
            }
        }
    };
    tryCollect(1);
    if (static_cast<int>(out.size()) < desiredCount)
    {
        tryCollect(0);
    }
    return static_cast<int>(out.size()) == desiredCount;
}

std::optional<ProceduralArenaResult> generatePalaceCourtyard(const ProceduralArenaRequest& request)
{
    ChessRunRandom rng(request.seed ^ 0x9e3779b97f4a7c15ULL);
    auto randInt = [&](int lo, int hi)
    {
        assert(hi >= lo);
        return lo + rng.nextInt(ChessRngStream::MapSelection, hi - lo + 1);
    };

    ArenaBuilder b(request.battlefieldId, ChessBattlefieldBiomeArchetype::PalaceCourtyard);

    // 1. Base exterior grass across the active diamond
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            b.setEarth(x, y, PalaceTiles::kGrass);
            b.setRole(x, y, ProceduralCellRole::VoidExterior);
        }
    }

    // 2. Parametric Main Hall + Courtyard + Side Wing Layout (room graph)
    const int hallW = randInt(11, 14);
    const int hallH = randInt(9, 12);
    const int hallX0 = 24 - hallW / 2;
    const int hallY0 = 28 - hallH / 2;
    const GridRect hall{ hallX0, hallY0, hallX0 + hallW - 1, hallY0 + hallH - 1 };

    // Courtyard wraps around the main hall by 4-6 tiles
    const int courtPad = randInt(4, 6);
    const GridRect court{
        std::max(6, hall.x0 - courtPad),
        std::max(6, hall.y0 - courtPad),
        std::min(kGrid - 8, hall.x1 + courtPad),
        std::min(kGrid - 8, hall.y1 + courtPad),
    };

    // Optional North & South side galleries attached to the main hall
    const bool hasNorthWing = randInt(0, 1) == 1 || (request.seed % 2 == 0);
    const bool hasSouthWing = randInt(0, 1) == 1 || (request.seed % 3 == 0);
    const GridRect northWing{
        hall.x0 + 1,
        hall.y0 - 4,
        hall.x1 - 1,
        hall.y0,
    };
    const GridRect southWing{
        hall.x0 + 2,
        hall.y1,
        hall.x1 - 2,
        hall.y1 + 4,
    };

    // 3. Paint courtyard flagstones
    for (int y = court.y0; y <= court.y1; ++y)
    {
        for (int x = court.x0; x <= court.x1; ++x)
        {
            b.setEarth(x, y, PalaceTiles::kFlagstone);
            b.setRole(x, y, ProceduralCellRole::CourtyardWalkable);
        }
    }

    // 4. Paint inlaid crimson carpet inside the main hall (inset 2 cells from hall walls)
    const GridRect carpet{ hall.x0 + 2, hall.y0 + 2, hall.x1 - 2, hall.y1 - 2 };
    for (int y = carpet.y0; y <= carpet.y1; ++y)
    {
        for (int x = carpet.x0; x <= carpet.x1; ++x)
        {
            int tile = PalaceTiles::kCarpetCenter;
            if (x == carpet.x0 && y == carpet.y0) tile = PalaceTiles::kCarpetCornerNW;
            else if (x == carpet.x1 && y == carpet.y0) tile = PalaceTiles::kCarpetCornerNE;
            else if (x == carpet.x0 && y == carpet.y1) tile = PalaceTiles::kCarpetCornerSW;
            else if (x == carpet.x1 && y == carpet.y1) tile = PalaceTiles::kCarpetCornerSE;
            else if (y == carpet.y0) tile = PalaceTiles::kCarpetEdgeN;
            else if (y == carpet.y1) tile = PalaceTiles::kCarpetEdgeS;
            else if (x == carpet.x0) tile = PalaceTiles::kCarpetEdgeW;
            else if (x == carpet.x1) tile = PalaceTiles::kCarpetEdgeE;
            b.setEarth(x, y, tile);
            b.setRole(x, y, ProceduralCellRole::MainHallCarpet);
        }
    }

    // 5. Build architectural walls with red corner pillars & clean wide doorways
    auto buildPerimeterWalls = [&](const GridRect& rect, bool useJadeLower)
    {
        const int nsTile = useJadeLower ? PalaceTiles::kWallJadeNS : PalaceTiles::kWallLatticeNS;
        const int ewTile = useJadeLower ? PalaceTiles::kWallJadeEW : PalaceTiles::kWallLatticeEW;
        for (int x = rect.x0; x <= rect.x1; ++x)
        {
            b.setBuilding(x, rect.y0, ewTile);
            b.setRole(x, rect.y0, ProceduralCellRole::WallStructure);
            b.setBuilding(x, rect.y1, ewTile);
            b.setRole(x, rect.y1, ProceduralCellRole::WallStructure);
        }
        for (int y = rect.y0; y <= rect.y1; ++y)
        {
            b.setBuilding(rect.x0, y, nsTile);
            b.setRole(rect.x0, y, ProceduralCellRole::WallStructure);
            b.setBuilding(rect.x1, y, nsTile);
            b.setRole(rect.x1, y, ProceduralCellRole::WallStructure);
        }
        // Crown all 4 corners with red lacquered palace pillars
        for (const Point corner : { Point{ rect.x0, rect.y0 }, Point{ rect.x1, rect.y0 },
                                    Point{ rect.x0, rect.y1 }, Point{ rect.x1, rect.y1 } })
        {
            b.setBuilding(corner.x, corner.y, PalaceTiles::kRedPillar);
            b.setRole(corner.x, corner.y, ProceduralCellRole::WallStructure);
        }
    };

    // Outer courtyard waist-high stone balustrades
    for (int x = court.x0; x <= court.x1; ++x)
    {
        b.setBuilding(x, court.y0, PalaceTiles::kBalustradeEW);
        b.setRole(x, court.y0, ProceduralCellRole::WallStructure);
        b.setBuilding(x, court.y1, PalaceTiles::kBalustradeEW);
        b.setRole(x, court.y1, ProceduralCellRole::WallStructure);
    }
    for (int y = court.y0; y <= court.y1; ++y)
    {
        b.setBuilding(court.x0, y, PalaceTiles::kBalustradeNS);
        b.setRole(court.x0, y, ProceduralCellRole::WallStructure);
        b.setBuilding(court.x1, y, PalaceTiles::kBalustradeNS);
        b.setRole(court.x1, y, ProceduralCellRole::WallStructure);
    }
    for (const Point c : { Point{ court.x0, court.y0 }, Point{ court.x1, court.y0 },
                           Point{ court.x0, court.y1 }, Point{ court.x1, court.y1 } })
    {
        b.setBuilding(c.x, c.y, PalaceTiles::kBalustradeCorner);
    }

    if (hasNorthWing && northWing.y0 > court.y0 + 1)
    {
        buildPerimeterWalls(northWing, true);
    }
    if (hasSouthWing && southWing.y1 < court.y1 - 1)
    {
        buildPerimeterWalls(southWing, true);
    }
    buildPerimeterWalls(hall, false);

    // 6. Carve guaranteed wide CombatLane doorways & central corridor (protects combat lanes from props!)
    const int doorY = hall.centerY();
    const int doorX = hall.centerX();
    // East & West main hall gates + central engagement lane
    carveLane(b, { court.x0 - 1, doorY }, { court.x1 + 1, doorY }, 1, PalaceTiles::kFlagstone);
    // North & South wing doorways connecting into the main hall
    if (hasNorthWing && northWing.y0 > court.y0 + 1)
    {
        carveLane(b, { doorX, hall.centerY() }, { doorX, northWing.y0 + 1 }, 1, PalaceTiles::kFlagstone);
    }
    if (hasSouthWing && southWing.y1 < court.y1 - 1)
    {
        carveLane(b, { doorX, hall.centerY() }, { doorX, southWing.y1 - 1 }, 1, PalaceTiles::kFlagstone);
    }
    // Restore crimson carpet tile artwork where the central combat lane crosses the carpet
    for (int y = carpet.y0; y <= carpet.y1; ++y)
    {
        for (int x = carpet.x0; x <= carpet.x1; ++x)
        {
            if (b.building(x, y) == 0 && b.role(x, y) == ProceduralCellRole::CombatLane)
            {
                int tile = PalaceTiles::kCarpetCenter;
                if (x == carpet.x0) tile = PalaceTiles::kCarpetEdgeW;
                else if (x == carpet.x1) tile = PalaceTiles::kCarpetEdgeE;
                else if (y == carpet.y0) tile = PalaceTiles::kCarpetEdgeN;
                else if (y == carpet.y1) tile = PalaceTiles::kCarpetEdgeS;
                b.setEarth(x, y, tile);
            }
        }
    }

    // Re-add red pillars flanking the east & west hall doorways
    for (const int py : { doorY - 2, doorY + 2 })
    {
        if (py > hall.y0 && py < hall.y1)
        {
            b.setBuilding(hall.x0, py, PalaceTiles::kRedPillar);
            b.setRole(hall.x0, py, ProceduralCellRole::WallStructure);
            b.setBuilding(hall.x1, py, PalaceTiles::kRedPillar);
            b.setRole(hall.x1, py, ProceduralCellRole::WallStructure);
        }
    }

    // 7. Semantic Prop Anchor Placement (NEVER inside CombatLane or spawn zones!)
    // 7a. Bookshelves & wardrobe flush against north interior wall corners of the main hall
    b.placeProp(hall.x0 + 1, hall.y0 + 1, PalaceTiles::kBookshelfA, 1, 1, "wall_north_shelf");
    b.placeProp(hall.x0 + 2, hall.y0 + 1, PalaceTiles::kBookshelfB, 1, 1, "wall_north_shelf");
    b.placeProp(hall.x1 - 1, hall.y0 + 1, PalaceTiles::kWardrobe, 1, 1, "wall_north_wardrobe");
    b.placeProp(hall.x1 - 2, hall.y0 + 1, PalaceTiles::kBonsai, 1, 1, "wall_north_bonsai");

    // 7b. Symmetrical Ming armchairs + bonsai in south hall corners (clear of combat lanes)
    b.placeProp(hall.x0 + 1, hall.y1 - 1, PalaceTiles::kChairLeft, 1, 1, "hall_corner_chair");
    b.placeProp(hall.x1 - 1, hall.y1 - 1, PalaceTiles::kChairRight, 1, 1, "hall_corner_chair");

    // 7c. Ceremonial war drums flanking the exterior east & west hall corners
    b.placeProp(hall.x1 + 1, hall.y1 - 1, PalaceTiles::kWarDrum, 1, 1, "courtyard_war_drum");
    b.placeProp(hall.x1 + 1, hall.y0 + 1, PalaceTiles::kWarDrum, 1, 1, "courtyard_war_drum");

    // 7d. Stone garden lanterns flanking the outer balustrade entryways
    b.placeProp(court.x0 + 1, doorY - 2, PalaceTiles::kStoneLantern, 1, 1, "gate_lantern");
    b.placeProp(court.x0 + 1, doorY + 2, PalaceTiles::kStoneLantern, 1, 1, "gate_lantern");
    b.placeProp(court.x1 - 1, doorY - 2, PalaceTiles::kStoneLantern, 1, 1, "gate_lantern");
    b.placeProp(court.x1 - 1, doorY + 2, PalaceTiles::kStoneLantern, 1, 1, "gate_lantern");

    // 7e. Exterior garden pine trees, wildflowers, and grass tufts strictly outside the courtyard
    for (int y = std::max(2, court.y0 - 6); y <= std::min(kGrid - 3, court.y1 + 6); ++y)
    {
        for (int x = std::max(2, court.x0 - 6); x <= std::min(kGrid - 3, court.x1 + 6); ++x)
        {
            if (b.role(x, y) != ProceduralCellRole::VoidExterior) continue;
            if (std::abs(y - doorY) <= 2) continue;    // keep outer gate approaches clean
            const int roll = randInt(0, 99);
            if (roll < 7 && ((x + y) % 2 == 0))
            {
                b.placeProp(x, y, (roll < 4) ? PalaceTiles::kPineTall : PalaceTiles::kPineMedium,
                    1, 1, "exterior_pine");
            }
            else if (roll < 14)
            {
                b.placeProp(x, y, PalaceTiles::kWildflowers, 1, 1, "exterior_wildflower");
            }
            else if (roll < 36)
            {
                b.placeProp(x, y, PalaceTiles::kGrassTuft, 1, 1, "exterior_grass");
            }
        }
    }

    // 8. Place ally spawns (east half of hall/carpet) and enemy spawns (west half of hall/carpet)
    const int midX = hall.centerX();
    const GridRect allyZone{ midX + 1, hall.y0 + 2, hall.x1 - 1, hall.y1 - 2 };
    const GridRect enemyZone{ hall.x0 + 1, hall.y0 + 2, midX - 1, hall.y1 - 2 };
    if (!collectSpawnsInRect(b, allyZone, request.allySlots, false, b.result().allySpawns)
        || !collectSpawnsInRect(b, enemyZone, request.enemySlots, true, b.result().enemySpawns))
    {
        return std::nullopt;
    }

    return std::move(b.result());
}

std::optional<ProceduralArenaResult> generateMountainCave(const ProceduralArenaRequest& request)
{
    ChessRunRandom rng(request.seed ^ 0xbf58476d1ce4e5b9ULL);
    auto randInt = [&](int lo, int hi)
    {
        assert(hi >= lo);
        return lo + rng.nextInt(ChessRngStream::MapSelection, hi - lo + 1);
    };

    ArenaBuilder b(request.battlefieldId, ChessBattlefieldBiomeArchetype::MountainCave);

    // 1. Seed solid cave rock outside active cavern bounds (12..44)
    std::array<std::uint8_t, kCells> open{};
    const GridRect bounds{ 12, 14, 42, 40 };
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            b.setEarth(x, y, ((x * 7 + y * 13) % 5 == 0) ? CaveTiles::kCaveFloorB : CaveTiles::kCaveFloorA);
            if (bounds.contains(x, y))
            {
                // Higher open bias near center so central cavern forms reliably
                const float dx = static_cast<float>(x - bounds.centerX()) / 15.0f;
                const float dy = static_cast<float>(y - bounds.centerY()) / 13.0f;
                const float dist = dx * dx + dy * dy;
                const int threshold = (dist < 0.55f) ? 68 : 42;
                open[cellIndex(x, y)] = (randInt(0, 99) < threshold) ? 1 : 0;
            }
        }
    }

    // 2. 4 iterations of cellular automata smoothing for organic cave walls
    for (int iter = 0; iter < 4; ++iter)
    {
        std::array<std::uint8_t, kCells> next{};
        for (int y = bounds.y0; y <= bounds.y1; ++y)
        {
            for (int x = bounds.x0; x <= bounds.x1; ++x)
            {
                int openNeighbors = 0;
                for (int dy = -1; dy <= 1; ++dy)
                {
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        if (dx == 0 && dy == 0) continue;
                        openNeighbors += open[cellIndex(x + dx, y + dy)];
                    }
                }
                next[cellIndex(x, y)] = (openNeighbors >= 5 || (open[cellIndex(x, y)] && openNeighbors >= 4)) ? 1 : 0;
            }
        }
        open = next;
    }

    // 3. Guarantee two spacious combat chambers + wide connecting cave gallery
    const Point enemyCenter{ bounds.x0 + 7, bounds.centerY() + randInt(-2, 2) };
    const Point allyCenter{ bounds.x1 - 7, bounds.centerY() + randInt(-2, 2) };
    auto carveCircle = [&](Point c, int r)
    {
        for (int dy = -r; dy <= r; ++dy)
        {
            for (int dx = -r; dx <= r; ++dx)
            {
                if (dx * dx + dy * dy <= r * r && inBounds(c.x + dx, c.y + dy))
                {
                    open[cellIndex(c.x + dx, c.y + dy)] = 1;
                }
            }
        }
    };
    carveCircle(enemyCenter, 5);
    carveCircle(allyCenter, 5);
    carveCircle({ bounds.centerX(), bounds.centerY() }, 4);

    // 4. Emit cave walls and floor roles
    for (int y = 0; y < kGrid; ++y)
    {
        for (int x = 0; x < kGrid; ++x)
        {
            if (open[cellIndex(x, y)])
            {
                b.setBuilding(x, y, 0);
                b.setRole(x, y, ProceduralCellRole::CourtyardWalkable);
            }
            else
            {
                b.setBuilding(x, y, CaveTiles::kCaveWall);
                b.setRole(x, y, ProceduralCellRole::WallStructure);
            }
        }
    }

    // 5. Carve guaranteed protected combat lane connecting the two chambers
    carveLane(b, enemyCenter, allyCenter, 1, CaveTiles::kCaveFloorA);

    // 6. Place decorative boulders strictly next to cave walls (never inside CombatLane)
    for (int y = bounds.y0 + 1; y < bounds.y1; ++y)
    {
        for (int x = bounds.x0 + 1; x < bounds.x1; ++x)
        {
            if (b.role(x, y) != ProceduralCellRole::CourtyardWalkable) continue;
            const bool touchesWall = (b.role(x - 1, y) == ProceduralCellRole::WallStructure)
                || (b.role(x + 1, y) == ProceduralCellRole::WallStructure)
                || (b.role(x, y - 1) == ProceduralCellRole::WallStructure)
                || (b.role(x, y + 1) == ProceduralCellRole::WallStructure);
            if (!touchesWall) continue;
            if (randInt(0, 99) < 12)
            {
                b.placeProp(x, y, (randInt(0, 1) == 0) ? CaveTiles::kCaveBoulder : CaveTiles::kCaveRockSmall,
                    1, 1, "cave_edge_rock");
            }
        }
    }

    const GridRect allyZone{ allyCenter.x - 3, allyCenter.y - 4, allyCenter.x + 3, allyCenter.y + 4 };
    const GridRect enemyZone{ enemyCenter.x - 3, enemyCenter.y - 4, enemyCenter.x + 3, enemyCenter.y + 4 };
    if (!collectSpawnsInRect(b, allyZone, request.allySlots, false, b.result().allySpawns)
        || !collectSpawnsInRect(b, enemyZone, request.enemySlots, true, b.result().enemySpawns))
    {
        return std::nullopt;
    }

    return std::move(b.result());
}

}    // namespace

std::optional<ProceduralArenaResult> ChessProceduralArenaGenerator::generate(const ProceduralArenaRequest& request)
{
    if (request.allySlots < kMinSpawnSlots || request.enemySlots < kMinSpawnSlots)
    {
        return std::nullopt;
    }
    switch (request.biome)
    {
    case ProceduralArenaBiome::PalaceCourtyard:
        return generatePalaceCourtyard(request);
    case ProceduralArenaBiome::MountainCave:
        return generateMountainCave(request);
    }
    return generatePalaceCourtyard(request);
}

bool ChessProceduralArenaGenerator::areAllSpawnsConnected(const ProceduralArenaResult& result)
{
    const BattlefieldData battlefield(&result.battlefield);
    std::vector<Point> allSpawns;
    allSpawns.reserve(result.allySpawns.size() + result.enemySpawns.size());
    allSpawns.insert(allSpawns.end(), result.allySpawns.begin(), result.allySpawns.end());
    allSpawns.insert(allSpawns.end(), result.enemySpawns.begin(), result.enemySpawns.end());
    if (allSpawns.empty())
    {
        return true;
    }

    assert(result.occupiedGrid.size() == static_cast<std::size_t>(kCells));
    std::vector<std::uint8_t> visited(kCells, 0);
    std::queue<Point> q;
    auto isWalkable = [&](int x, int y) -> bool
    {
        if (!battlefield.canWalk(x, y)) return false;
        return result.occupiedGrid[cellIndex(x, y)] == 0;
    };
    const Point start = allSpawns.front();
    if (!isWalkable(start.x, start.y))
    {
        return false;
    }
    visited[cellIndex(start.x, start.y)] = 1;
    q.push(start);
    constexpr int kDirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    while (!q.empty())
    {
        const Point cur = q.front();
        q.pop();
        for (const auto& d : kDirs)
        {
            const int nx = cur.x + d[0];
            const int ny = cur.y + d[1];
            if (!isWalkable(nx, ny)) continue;
            const int idx = cellIndex(nx, ny);
            if (visited[idx]) continue;
            visited[idx] = 1;
            q.push({ nx, ny });
        }
    }
    for (const Point p : allSpawns)
    {
        if (!inBounds(p.x, p.y) || !visited[cellIndex(p.x, p.y)]) return false;
    }
    return true;
}

}    // namespace KysChess
