#include "BattleSceneRenderMath.h"
#include "BattlefieldData.h"
#include "battle/BattleMath.h"
#include "BiomeKit.h"
#include "ChessBattleMapCatalog.h"
#include "ChessReplayHash.h"

#include <algorithm>
#include <array>
#include <bit>
#include <queue>
#include <set>

#include <catch2/catch_test_macros.hpp>

using namespace KysChess;

namespace
{

constexpr int kGrid = BiomeKitScenePlan::kGridSize;
constexpr int kCells = BiomeKitScenePlan::kCellCount;

ChessBattlefieldDefinition makeEmptyBattlefield(int id)
{
    ChessBattlefieldDefinition def;
    def.id = id;
    def.layers.assign(static_cast<std::size_t>(kCells * 2), 0);
    return def;
}

void setEarth(ChessBattlefieldDefinition& def, int x, int y, int tile)
{
    def.layers[static_cast<std::size_t>(y * kGrid + x)] = static_cast<std::int16_t>(tile * 2);
}

void setBldg(ChessBattlefieldDefinition& def, int x, int y, int tile)
{
    def.layers[static_cast<std::size_t>(kCells + y * kGrid + x)] = static_cast<std::int16_t>(tile * 2);
}

}    // namespace

TEST_CASE("Observatory caves fit a complete star chart without changing collision", "[chess][biome_kit]")
{
    using namespace ChessHubKitSprite;
    for (const int side : {7, 8, 12})
    {
        auto field = makeEmptyBattlefield(16);
        for (int y = 20; y < 20 + side; ++y)
            for (int x = 23; x < 23 + side; ++x)
                setEarth(field, x, y, 1859);
        const auto cave = resolveBattlefieldBiomeKit(field);
        const auto stars = resolveBattlefieldBiomeKit(field, BiomeThemeOverride::StarTerrace);
        REQUIRE(cave);
        REQUIRE(stars);
        CHECK(std::ranges::equal(cave->cells, stars->cells, {}, &BiomeKitCellLayers::occupied, &BiomeKitCellLayers::occupied));
        CHECK(stars->mountedLightSprite.spriteId == kStarPillar);
        CHECK_FALSE(stars->mountedLights.empty());
        const int margin = (side - 8) / 2;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                const auto ref = stars->at(23 + x, 20 + y).ground;
                if (side < 8) CHECK(ref.pack == BiomeKitPack::MountainCave);
                else
                {
                    CHECK(ref.pack == BiomeKitPack::ChessHubs);
                    const int u = x - margin, v = y - margin;
                    if (u >= 0 && u < 8 && v >= 0 && v < 8)
                        CHECK(ref.spriteId == kStarChart + 8 * v + u);
                    else
                        CHECK(ref.spriteId == kStarPaving + (u & 3) + 4 * (v & 3));
                }
            }
    }
}

TEST_CASE("Sanctum basalt wraps continuously along walls and around corners", "[chess][biome_kit]")
{
    using BattleSceneRenderMath::basaltFace;
    const Rect strip{57, 23, 512, 208};
    const Point step[] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    for (int x = 20; x < 24; ++x)
        for (int edge = 0; edge < 4; ++edge)
        {
            CAPTURE(x, edge);
            const auto face = basaltFace(strip, {x, 21}, edge);
            CHECK(std::abs(face.w) == 128);
            CHECK(face.y == strip.y);
            CHECK(face.h == strip.h);
            const auto next = basaltFace(strip, {x + step[edge].x, 21 + step[edge].y}, edge);
            const auto corner = basaltFace(strip, {x, 21}, (edge + 1) % 4);
            const int insideEdge = (edge + 3) % 4;
            const auto inside = basaltFace(strip, Point{x, 21} + step[edge] + step[insideEdge], insideEdge);
            const int end = (face.x + face.w - strip.x) % strip.w;
            CHECK(end == (next.x - strip.x) % strip.w);
            CHECK(end == (corner.x - strip.x) % strip.w);
            CHECK(end == (inside.x - strip.x) % strip.w);
        }
}

TEST_CASE("Cave contours keep all shared edges welded and diagonal contacts intact", "[chess][biome_kit]")
{
    using BattleSceneRenderMath::CaveCurve;
    BiomeKitScenePlan plan;
    plan.cells.resize(kCells);
    const BiomeKitSpriteRef rock{BiomeKitPack::MountainCave, CaveKitSprite::kCaveCliffBase};
    for (int mask = 0; mask < 16; ++mask)
    {
        CAPTURE(mask);
        for (int i = 0; i < 4; ++i)
            plan.at(31 + i % 2, 31 + i / 2).foregroundPrimary = mask & (1 << i) ? rock : BiomeKitSpriteRef{};
        const auto a = CaveCurve::cap(plan, 31, 31);
        const auto b = CaveCurve::cap(plan, 32, 31);
        const auto c = CaveCurve::cap(plan, 31, 32);
        const auto d = CaveCurve::cap(plan, 32, 32);
        const auto corner = a.offset(1, 1);
        const int count = std::popcount(unsigned(mask));
        CHECK(corner.norm() == ((count == 1 || count == 3) ? 12 : 0));
        for (int j = 0; j <= CaveCurve::steps; ++j)
        {
            const float t = float(j) / CaveCurve::steps;
            CHECK((a.offset(1, t) - b.offset(0, t)).norm() == 0);
            CHECK((a.offset(t, 1) - c.offset(t, 0)).norm() == 0);
            CHECK((b.offset(t, 1) - d.offset(t, 0)).norm() == 0);
            CHECK((c.offset(1, t) - d.offset(0, t)).norm() == 0);
            CHECK((a.offset(1, t) - a.edge(1).offset(t, .5f)).norm() == 0);
            CHECK((a.offset(t, 1) - a.edge(2).offset(1 - t, 1)).norm() == 0);
        }
    }
}

TEST_CASE("Cave occlusion follows the curved cap and wall from either side", "[chess][biome_kit]")
{
    using namespace BattleSceneRenderMath;
    BiomeKitScenePlan plan;
    plan.cells.resize(kCells);
    plan.at(32, 32).foregroundPrimary = {BiomeKitPack::MountainCave, CaveKitSprite::kCaveCliffBase};
    const auto curve = CaveCurve::cap(plan, 32, 32);
    auto cap = paperCaveCellCorners(32, 32, 64, 36);
    for (auto& corner : cap) corner.z = 84;
    // The old sharp tip no longer hides the fighter. Just inside the arc it still does.
    auto vertical = [&](float y) {
        return caveSightlineDistance(cap, curve, {2304, y, 160}, {2304, y, 0});
    };
    CHECK(vertical(2304 - 33) < 0);
    CHECK(vertical(2304 - 20) > 0);
    const std::array<Pointf, 4> side{cap[0], cap[1], cap[1] - Pointf{0, 0, 84}, cap[0] - Pointf{0, 0, 84}};
    const Pointf eye{2322, 2200, 45}, torso{2322, 2304, 45};
    CHECK(caveSightlineDistance(side, curve.edge(0), eye, torso) > 0);
    CHECK(caveSightlineDistance(side, curve.edge(0), torso, eye) > 0);
    CHECK(caveSightlineDistance(side, curve.edge(0), eye, {2322, 2240, 45}) < 0);
    // Outer ends feather over the next few pixels. Interior segments must never extend beyond the wall.
    CHECK(caveSightlineDistance(side, curve.edge(0), {2301, 2200, 45}, {2301, 2304, 45}) == -3);
    CHECK(caveSightlineDistance(side, curve.edge(0), {2400, 2307, 45}, {2304, 2307, 45}) == -3);
    CHECK(caveSightlineDistance(side, curve.edge(0), {2329, 2200, 45}, {2329, 2304, 45}) < -12);

    plan.at(31, 32).foregroundPrimary = plan.at(32, 31).foregroundPrimary = plan.at(32, 32).foregroundPrimary;
    const auto concave = CaveCurve::cap(plan, 32, 32);
    CHECK(caveSightlineDistance(cap, concave, {2304, 2262, 160}, {2304, 2262, 0}) > 0);
    CHECK(caveSightlineDistance(cap, concave, {2304, 2250, 160}, {2304, 2250, 0}) < 0);
    CHECK(caveSightlineDistance(cap, concave, {2304, 2200, 160}, {2304, 2200, 0}) < -12);
}

TEST_CASE("Cave wall lights face the passage and never obstruct sight above the cap", "[chess][biome_kit]")
{
    using namespace BattleSceneRenderMath;
    auto cap = paperCaveCellCorners(32, 32, 64, 36);
    for (auto& corner : cap) corner.z = 84;
    for (int i : {1, 2})
    {
        const std::array<Pointf, 4> face{cap[i], cap[i+1], cap[i+1] - Pointf{0, 0, 84}, cap[i] - Pointf{0, 0, 84}};
        const Pointf center{2304, 2304, 0};
        const Pointf outward{i == 1 ? 36.f : -36.f, 36, 0};
        CHECK(wallFacesCamera(face, center + outward));
        CHECK_FALSE(wallFacesCamera(face, center - outward));
        for (float z : {54.f, 125.f})
        {
            const auto target = center + Pointf{0, 0, z};
            CHECK((caveSightlineDistance(face, {}, target + outward, target) > 0) == (z < 84));
        }
    }
}

TEST_CASE("BiomeKit registry and full-map earth capability checks", "[chess][biome_kit]")
{
    for (const int id : { 0, 4, 5, 8, 10, 16, 20, 21, 23, 24 })
    {
        CHECK(hasBiomeKitBattlefield(id));
        CHECK_FALSE(requiredBiomeKitPacksForBattlefield(id).empty());
    }
    CHECK_FALSE(hasBiomeKitBattlefield(99));
    CHECK(requiredBiomeKitPacksForBattlefield(99).empty());

    CHECK(biomeKitTextureGroup(BiomeKitPack::PalaceEstate) == "kit-palace-estate");
    CHECK(biomeKitTextureGroup(BiomeKitPack::SharedNature) == "kit-shared-nature");
    CHECK(biomeKitTextureGroup(BiomeKitPack::MountainSect) == "kit-mountain-sect");
    CHECK(biomeKitTextureGroup(BiomeKitPack::SnowMountain) == "kit-snow-mountain");
    CHECK(biomeKitTextureGroup(BiomeKitPack::MountainCave) == "kit-mountain-cave");
    CHECK(isBiomeKitTextureGroup("kit-mountain-sect"));
    CHECK(isBiomeKitTextureGroup("kit-palace-estate"));
    CHECK_FALSE(isBiomeKitTextureGroup("smap"));
    CHECK(validateBiomeKitSchemaContent("biome-kit-v5"));
    CHECK(validateBiomeKitSchemaContent("biome-kit-v5\r\n"));
    CHECK_FALSE(validateBiomeKitSchemaContent(""));
    CHECK_FALSE(validateBiomeKitSchemaContent("biome-kit-v4\n"));

    for (const int base : {ChessHubKitSprite::kPeachPaving, ChessHubKitSprite::kStarPaving})
        CHECK(remapPeriodicBiomeKitGround({BiomeKitPack::ChessHubs, base}, -1, 66)
            == BiomeKitSpriteRef{BiomeKitPack::ChessHubs, base + 11});

    // Paper 2.5D border extension remaps all MountainSect 4x4 ground sets (including bluestone, temple stone, granite, wood).
    CHECK(remapPeriodicBiomeKitGround({ BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase + 3 }, 64, 32)
        == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase });
    CHECK(remapPeriodicBiomeKitGround({ BiomeKitPack::MountainSect, SectKitSprite::kGroundTempleStoneBase }, 65, 33)
        == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundTempleStoneBase + 5 });
    CHECK(remapPeriodicBiomeKitGround({ BiomeKitPack::MountainSect, SectKitSprite::kGroundGraniteRidgeBase }, -1, -1)
        == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundGraniteRidgeBase + 15 });
    CHECK(remapPeriodicBiomeKitGround({ BiomeKitPack::MountainSect, SectKitSprite::kGroundWoodPlankBase }, 66, 32)
        == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundWoodPlankBase + 2 });

    const auto packs23 = requiredBiomeKitPacksForBattlefield(23);
    REQUIRE(packs23.size() == 2);
    CHECK(packs23[0] == BiomeKitPack::PalaceEstate);
    CHECK(packs23[1] == BiomeKitPack::SharedNature);

    const auto packs0 = requiredBiomeKitPacksForBattlefield(0);
    REQUIRE(packs0.size() == 1);
    CHECK(packs0[0] == BiomeKitPack::SnowMountain);

    const auto packs16 = requiredBiomeKitPacksForBattlefield(16);
    REQUIRE(packs16.size() == 1);
    CHECK(packs16[0] == BiomeKitPack::MountainCave);

    const auto packs20 = requiredBiomeKitPacksForBattlefield(20);
    REQUIRE(packs20.size() == 3);
    CHECK(packs20[0] == BiomeKitPack::PalaceEstate);
    CHECK(packs20[1] == BiomeKitPack::SharedNature);
    CHECK(packs20[2] == BiomeKitPack::MountainSect);

    CHECK_FALSE(supportsFullMapEarthCanvas(4096, false));
    CHECK(supportsFullMapEarthCanvas(4608, false));
    CHECK(supportsFullMapEarthCanvas(8192, false));
    CHECK(supportsFullMapEarthCanvas(0, false));
    CHECK_FALSE(supportsFullMapEarthCanvas(8192, true));

    const auto nonKit = makeEmptyBattlefield(99);
    CHECK_FALSE(resolveBattlefieldBiomeKit(nonKit).has_value());
}

TEST_CASE("Reedbend has two independent crossings and clear formation slots", "[chess][biome_kit]")
{
    ChessGameContentData data;
    ChessRiversideMap::addTo(data);
    const auto& field = data.battlefields.at(ChessRiversideMap::BattlefieldId);
    const auto& map = data.battleMaps.at(ChessRiversideMap::BattleId);
    const auto* catalog = ChessBattleMapCatalog::find(map.id);
    REQUIRE(catalog);
    const BattlefieldData terrain(&field);
    const auto plan = resolveBattlefieldBiomeKit(field);
    REQUIRE(plan);
    const BiomeKitSpriteRef river{BiomeKitPack::Riverside, RiversideKitSprite::kGroundRiverBase};
    CHECK(isBiomeKitTextureGroup(biomeKitTextureGroup(river.pack)));
    CHECK(remapPeriodicBiomeKitGround(river, 29, -1)
        == BiomeKitSpriteRef{river.pack, RiversideKitSprite::kGroundRiverBase + 13});
    const auto blendedGround = [](int x, int y) {
        return BiomeKitSpriteRef{BiomeKitPack::Riverside, RiversideKitSprite::kGroundBlendBase + x + y * kGrid};
    };
    CHECK(plan->at(28, 33).ground == blendedGround(28, 33));
    CHECK(plan->at(29, 33).ground == blendedGround(29, 33));
    CHECK(plan->at(31, 35).ground == blendedGround(31, 35));
    CHECK(plan->at(31, 36).ground == blendedGround(31, 36));
    CHECK(plan->extendedGround(26, -1) == blendedGround(26, 3));
    CHECK(plan->extendedGround(26, 64) == blendedGround(26, 60));
    CHECK(plan->at(31, 33).ground.pack == BiomeKitPack::Riverside);
    CHECK(terrain.isWater(31, 33));
    CHECK_FALSE(terrain.canWalk(31, 33));
    const auto animatedTile = [&](int x, int y) {
        return std::ranges::find_if(plan->groundAnimations, [&](const auto& tile) {
            return tile.cell.x == x && tile.cell.y == y;
        });
    };
    const auto midstream = animatedTile(31, 33);
    const auto shoreline = animatedTile(29, 33);
    REQUIRE(midstream != plan->groundAnimations.end());
    REQUIRE(shoreline != plan->groundAnimations.end());
    CHECK(midstream->sprite == BiomeKitSpriteRef{BiomeKitPack::Riverside, RiversideKitSprite::kWaterMotionBase + 15 * 16 + 7});
    CHECK(shoreline->sprite == BiomeKitSpriteRef{BiomeKitPack::Riverside, RiversideKitSprite::kWaterMotionBase + 6 * 16 + 5});
    CHECK(animatedTile(31, 30) == plan->groundAnimations.end());
    CHECK(animatedTile(31, 37) == plan->groundAnimations.end());
    CHECK(std::ranges::all_of(plan->groundAnimations, [&](const auto& tile) {
        return terrain.isWater(tile.cell.x, tile.cell.y) && !terrain.canWalk(tile.cell.x, tile.cell.y);
    }));
    CHECK(plan->at(27, 24).foregroundPrimary
        == BiomeKitSpriteRef{BiomeKitPack::Riverside, RiversideKitSprite::kShorePropBase + 2});
    CHECK(plan->at(31, 25).occupied);
    CHECK_FALSE(terrain.canWalk(31, 25));
    CHECK(plan->at(31, 25).paperRail
        == BiomeKitSpriteRef{BiomeKitPack::Riverside, RiversideKitSprite::kPaperRailBase + 10});
    CHECK(BattleSceneRenderMath::paperCellWallHeight(&plan->at(31, 25)) == 0.0f);
    CHECK(plan->mountedLights.empty());
    using enum BiomeThemeOverride;
    for (auto theme : {SpringBamboo, PeachValley, SongshanAutumn, PalaceFinale})
        CHECK(resolveBattlefieldBiomeKit(field, theme)->mountedLights.empty());
    for (auto theme : {JiangnanRiverside, StarTerrace, SnowPeak, SanctumGauntlet})
    {
        const auto dim = resolveBattlefieldBiomeKit(field, theme);
        REQUIRE(dim->mountedLights.size() == 4);
        CHECK(std::ranges::contains(dim->requiredPacks, kMountedBeacon.pack));
        for (const auto& [p, spill] : dim->mountedLights)
        {
            CHECK((p.x == 27 || p.x == 36));
            CHECK((p.y == 25 || p.y == 30));
            CHECK(dim->at(p.x, p.y).paperRail.valid());
            CHECK(dim->at(p.x, p.y).occupied);
            CHECK_FALSE(dim->at(p.x + spill.x, p.y + spill.y).occupied);
            CHECK(spill.y == (p.y == 25 ? 1 : -1));
        }
        CHECK(std::ranges::none_of(dim->cells, [](const auto& cell) { return isLuminousKitProp(cell.foregroundPrimary); }));
    }
    CHECK(plan->at(26, 27).ground == blendedGround(26, 27));
    CHECK(plan->at(27, 27).ground == blendedGround(27, 27));
    CHECK(plan->at(36, 27).ground == blendedGround(36, 27));
    CHECK(plan->at(37, 27).ground == blendedGround(37, 27));
    for (int railY : {25, 30})
    {
        CHECK(plan->at(28, railY).ground == blendedGround(28, railY));
        CHECK(plan->at(35, railY).ground == blendedGround(35, railY));
        for (int waterX : {29, 31, 34})
        {
            CHECK(plan->at(waterX, railY).ground.pack == BiomeKitPack::MountainSect);
        }
    }
    for (int y = 26; y <= 29; ++y)
    {
        CHECK(terrain.canWalk(31, y));
        CHECK(plan->at(31, y).ground.pack == BiomeKitPack::MountainSect);
    }
    for (int y = 36; y <= 38; ++y)
    {
        CHECK(terrain.canWalk(31, y));
        CHECK(plan->at(31, y).ground.spriteId >= RiversideKitSprite::kGroundFordBase);
        CHECK(plan->at(31, y).ground.pack == BiomeKitPack::Riverside);
    }

    std::set<std::pair<int, int>> spawns;
    const auto checkSpawn = [&](Point p) {
        CAPTURE(p.x, p.y);
        CHECK(terrain.canWalk(p.x, p.y));
        CHECK(spawns.emplace(p.x, p.y).second);
    };
    REQUIRE(catalog->teammatePositions.size() == 11);
    for (const auto* group : {&catalog->teammatePositions, &catalog->allyClonePositions, &catalog->enemyClonePositions})
    {
        for (Point p : *group) checkSpawn(p);
    }
    REQUIRE(map.enemyX.size() == catalog->enemyCapacity);
    REQUIRE(map.enemyX.size() == map.enemyY.size());
    for (std::size_t i = 0; i < map.enemyX.size(); ++i) checkSpawn({map.enemyX[i], map.enemyY[i]});

    const auto countReachableSpawns = [&](bool openBridge, bool openFord) {
        std::array<bool, kCells> visited{};
        std::queue<Point> pending;
        const Point start = catalog->teammatePositions.back();
        pending.push(start);
        visited[start.x + start.y * kGrid] = true;
        const std::array<Point, 4> neighbors{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
        while (!pending.empty())
        {
            const Point position = pending.front();
            pending.pop();
            for (const auto& step : neighbors)
            {
                const Point next{position.x + step.x, position.y + step.y};
                if (!terrain.canWalk(next.x, next.y)) continue;
                const int index = next.x + next.y * kGrid;
                const int tile = field.layers[index] / 2;
                if (visited[index] || (!openBridge && tile == ChessRiversideMap::BridgeTile)
                    || (!openFord && tile == ChessRiversideMap::FordTile)) continue;
                visited[index] = true;
                pending.push(next);
            }
        }
        return static_cast<std::size_t>(std::ranges::count_if(spawns, [&](const auto& p) {
            return visited[p.first + p.second * kGrid];
        }));
    };
    CHECK(countReachableSpawns(true, false) == spawns.size());
    CHECK(countReachableSpawns(false, true) == spawns.size());
    CHECK(countReachableSpawns(false, false) == catalog->teammatePositions.size() + catalog->allyClonePositions.size());
}

TEST_CASE("BiomeKit resolves ground transitions, carpet gold borders, and autotiled walls",
    "[chess][biome_kit]")
{
    auto bf = makeEmptyBattlefield(23);

    // 3x3 crimson carpet rectangle at x=10..12, y=10..12 surrounded by terrace pavers.
    for (int y = 8; y <= 14; ++y)
    {
        for (int x = 8; x <= 14; ++x)
        {
            setEarth(bf, x, y, 577);
        }
    }
    for (int y = 10; y <= 12; ++y)
    {
        for (int x = 10; x <= 12; ++x)
        {
            setEarth(bf, x, y, 587);
        }
    }

    // Grass bordering a 2x3 packed-earth patch to verify 8-neighbor C0-continuous soil/grass transitions.
    setEarth(bf, 20, 20, 35);
    setEarth(bf, 21, 19, 32);
    setEarth(bf, 21, 20, 32);
    setEarth(bf, 21, 21, 32);
    setEarth(bf, 22, 20, 32);
    // Isolated 1-tile dirt patch surrounded by grass rounds all 4 corners (code 80).
    setEarth(bf, 25, 25, 32);

    // Interior timber L-corner with a pillar and carved palace double door.
    setBldg(bf, 10, 8, 915);
    setBldg(bf, 11, 8, 1134);
    setBldg(bf, 12, 8, 979);
    setBldg(bf, 12, 9, 902);

    // Diagonal stone courtyard corner closure requires two perpendicular balustrade runs of length >= 2:
    // Top-right outer corner (30,10) meets W run (28..29,10) and S run (30,11..12); interior (29,11) stays open.
    setBldg(bf, 28, 10, 1420);
    setBldg(bf, 29, 10, 1421);
    setBldg(bf, 30, 11, 1418);
    setBldg(bf, 30, 12, 1417);
    setBldg(bf, 30, 13, 1416);

    // Mid-east outer corner (30,25) meets N run (30,23..24) and E run (31..32,25); exterior (31,24) stays open.
    setBldg(bf, 30, 23, 1416);
    setBldg(bf, 30, 24, 1417);
    setBldg(bf, 31, 25, 1420);
    setBldg(bf, 32, 25, 1421);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());

    // Carpet center uses periodic interior; NW corner (10,10) exposes N(1)+W(8) = mask 9.
    const auto& center = plan->at(11, 11);
    CHECK(center.ground.pack == BiomeKitPack::PalaceEstate);
    CHECK(center.ground.spriteId == PalaceKitSprite::kGroundCarpetBase + (11 % 4) + (11 % 4) * 4);

    const auto& nwCorner = plan->at(10, 10);
    CHECK(nwCorner.ground.spriteId == PalaceKitSprite::kGroundCarpetBorderBase + (9 - 1));

    // Grass cell (20,20) borders a straight E dirt wall (q=(0,1,1,0), code=12; shared edge parity (20+1+20)&1 == 1 -> alt E).
    const auto& grassEdge = plan->at(20, 20);
    CHECK(grassEdge.ground.pack == BiomeKitPack::SharedNature);
    CHECK(grassEdge.groundOverlay == BiomeKitSpriteRef{ BiomeKitPack::SharedNature, NatureKitSprite::kDirtOnGrassStraightAltBase + 1 });
    // Matching dirt cell (21,20) sees grass on its straight W edge (q=(1,0,0,1), code=28; shared parity (21+20)&1 == 1 -> alt W).
    CHECK(plan->at(21, 20).groundOverlay == BiomeKitSpriteRef{ BiomeKitPack::SharedNature, NatureKitSprite::kGrassOnEarthStraightAltBase + 3 });
    // Isolated 1-tile dirt cell (25,25) gets full-surround grass encroachment (q=(2,2,2,2), code=80).
    CHECK(plan->at(25, 25).groundOverlay == BiomeKitSpriteRef{ BiomeKitPack::SharedNature, NatureKitSprite::kGrassOnEarthBlobBase + (80 - 1) });

    // Interior wall + door + corner pillar bitmask checks.
    CHECK(plan->at(11, 8).foregroundPrimary.spriteId == PalaceKitSprite::kIntDoorEw);
    // Corner pillar at (12,8) connects to W(8) door and S(4) wall => bitmask 12 + secondary wall-crowned finial.
    CHECK(plan->at(12, 8).foregroundPrimary.spriteId == PalaceKitSprite::kIntWallBase + 12);
    CHECK(plan->at(12, 8).foregroundSecondary.spriteId == PalaceKitSprite::kWallFinial);

    // Closed outer balustrade corners at (30,10) [S+W = 12] and (30,25) [N+E = 3] are occupied,
    // while interior (29,11..13) and exterior (31,24) never cascade into phantom railings.
    CHECK(plan->at(30, 10).foregroundPrimary.spriteId == PalaceKitSprite::kBalustradeBase + 12);
    CHECK(plan->at(30, 10).occupied);
    CHECK(plan->at(30, 25).foregroundPrimary.spriteId == PalaceKitSprite::kBalustradeBase + 3);
    CHECK(plan->at(30, 25).occupied);
    for (int y = 11; y <= 13; ++y)
    {
        CHECK_FALSE(plan->at(29, y).foregroundPrimary.valid());
        CHECK_FALSE(plan->at(29, y).occupied);
    }
    CHECK_FALSE(plan->at(31, 24).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(31, 24).occupied);

    // BattlefieldData walkability matches BiomeKit occupancy for closed outer corners and open interior cells.
    const BattlefieldData terrain(&bf);
    CHECK_FALSE(terrain.canWalk(30, 10));
    CHECK_FALSE(terrain.canWalk(30, 25));
    CHECK(terrain.canWalk(29, 11));
    CHECK(terrain.canWalk(29, 12));
    CHECK(terrain.canWalk(31, 24));
}

TEST_CASE("BiomeKit reserves complete multi-tile occupancy for uncut 2x2 and 1x2 hero prefabs",
    "[chess][biome_kit]")
{
    auto bf = makeEmptyBattlefield(23);

    // 2x2 Royal red banquet table anchored at frontmost cell (21, 41).
    setBldg(bf, 20, 40, 1382);
    setBldg(bf, 21, 40, 1381);
    setBldg(bf, 20, 41, 1379);
    setBldg(bf, 21, 41, 1380);

    // 2x2 Flipped canopy bed anchored at (6, 36).
    setBldg(bf, 5, 35, 1289);
    setBldg(bf, 6, 35, 1290);
    setBldg(bf, 5, 36, 1286);
    setBldg(bf, 6, 36, 1287);

    // 2x2 Marble dining table anchored at (6, 28) with raw building == 0 at (5, 27).
    setBldg(bf, 6, 27, 1344);
    setBldg(bf, 5, 28, 1342);
    setBldg(bf, 6, 28, 1343);

    // 2x2 Canopy bed anchored at (12, 41) with raw building == 0 at (12, 40).
    setBldg(bf, 11, 40, 1237);
    setBldg(bf, 11, 41, 1236);
    setBldg(bf, 12, 41, 1238);

    // 1x2 Stone Paifang gate archways flanking unpaired middle east-gate pieces around brazier (53,29).
    setBldg(bf, 53, 26, 1805);
    setBldg(bf, 53, 27, 1804);
    setBldg(bf, 53, 28, 1805);
    setBldg(bf, 53, 29, 1292);
    setBldg(bf, 53, 30, 1804);
    setBldg(bf, 53, 31, 1805);
    setBldg(bf, 53, 32, 1804);
    setBldg(bf, 54, 27, 1807);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());
    const BattlefieldData terrain(&bf);

    // Banquet table draws once at (21,41), binds all 4 cells to kBanquet2x2 for atomic fallback, and occupies all 4 cells.
    CHECK(plan->at(21, 41).foregroundPrimary.spriteId == PalaceKitSprite::kBanquet2x2);
    CHECK_FALSE(plan->at(20, 40).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(21, 40).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(20, 41).foregroundPrimary.valid());
    for (int y = 40; y <= 41; ++y)
    {
        for (int x = 20; x <= 21; ++x)
        {
            CHECK(plan->at(x, y).occupied);
            CHECK_FALSE(terrain.canWalk(x, y));
        }
    }

    // Marble table and canopy bed block battle simulation on their empty-building 2x2 corners too.
    CHECK(plan->at(6, 28).foregroundPrimary.spriteId == PalaceKitSprite::kMarbleTable2x2);
    CHECK(plan->at(5, 27).occupied);
    CHECK_FALSE(terrain.canWalk(5, 27));
    CHECK(plan->at(12, 41).foregroundPrimary.spriteId == PalaceKitSprite::kCanopyBed2x2);
    CHECK(plan->at(12, 40).occupied);
    CHECK_FALSE(terrain.canWalk(12, 40));

    // Flipped canopy bed draws once at (6,36) and occupies all four cells (5..6, 35..36).
    CHECK(plan->at(6, 36).foregroundPrimary.spriteId == PalaceKitSprite::kCanopyBed2x2Flip);
    for (int y = 35; y <= 36; ++y)
    {
        for (int x = 5; x <= 6; ++x)
        {
            CHECK(plan->at(x, y).occupied);
            CHECK_FALSE(terrain.canWalk(x, y));
        }
    }

    // Paired paifangs slice cleanly; unpaired 1805/1804 flanking the central brazier render as gate columns (no invisible blockers).
    CHECK(plan->at(53, 26).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangBack);
    CHECK(plan->at(53, 27).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangFront);
    CHECK(plan->at(53, 28).foregroundPrimary.spriteId == PalaceKitSprite::kPillar);
    CHECK(plan->at(53, 29).foregroundPrimary.spriteId == PalaceKitSprite::kBrazier);
    CHECK(plan->at(53, 30).foregroundPrimary.spriteId == PalaceKitSprite::kPillar);
    CHECK(plan->at(53, 31).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangBack);
    CHECK(plan->at(53, 32).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangFront);
    for (int y = 26; y <= 32; ++y)
    {
        CHECK(plan->at(53, y).occupied);
        CHECK_FALSE(terrain.canWalk(53, y));
    }
    // Stairs at (54,27) render as a ground overlay and preserve occupancy.
    CHECK(plan->at(54, 27).groundOverlay.spriteId == PalaceKitSprite::kStairsE);
    CHECK(plan->at(54, 27).occupied);
    CHECK_FALSE(terrain.canWalk(54, 27));

    // Odd raw building value 1 (1 / 2 == 0, raw > 0) stays occupied to match BattlefieldData and BattleSceneMapState.
    bf.layers[static_cast<std::size_t>(kCells + 15 * kGrid + 15)] = 1;
    const auto oddPlan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(oddPlan.has_value());
    CHECK(oddPlan->at(15, 15).occupied);
    CHECK_FALSE(BattlefieldData(&bf).canWalk(15, 15));
}

TEST_CASE("ChessGameContent fingerprint includes effective BiomeKit occupancy for replay safety",
    "[chess][biome_kit]")
{
    auto rawV2Digest = [](const ChessGameContentData& data) {
        constexpr int kCombatRulesVersion = 2;
        const std::vector<std::pair<int, int>> emptyPairVec;
        const std::vector<std::tuple<int>> emptyTupleVec;
        return chessBeveSha256(
            "KYS_CHESS_CONTENT_V2",
            kCombatRulesVersion,
            data.difficulty,
            data.balance,
            data.attackTags,
            emptyPairVec,
            emptyPairVec,
            data.items,
            data.poolRoleIds,
            emptyTupleVec,
            emptyTupleVec,
            emptyTupleVec,
            data.neigongConfig,
            emptyTupleVec,
            emptyTupleVec,
            data.battleMaps,
            data.battlefields);
    };

    // Non-kit battlefield matches the un-folded V2 digest exactly.
    ChessGameContentData nonKitData;
    nonKitData.battlefields[22] = makeEmptyBattlefield(22);
    REQUIRE(ChessGameContent(nonKitData).contentFingerprint() == rawV2Digest(nonKitData));

    // BiomeKit battlefield 23 folds resolved occupancy into the digest so removing the fold fails this check.
    ChessGameContentData kitData;
    auto field23 = makeEmptyBattlefield(23);
    setBldg(field23, 6, 28, 1343);
    kitData.battlefields[23] = field23;
    const auto baseDigest = rawV2Digest(kitData);
    const auto actualDigest = ChessGameContent(kitData).contentFingerprint();
    CHECK(actualDigest != baseDigest);

    const auto plan = resolveBattlefieldBiomeKit(field23);
    REQUIRE(plan.has_value());
    std::vector<std::uint8_t> occupied(kCells, 0);
    for (int i = 0; i < kCells; ++i)
    {
        occupied[static_cast<std::size_t>(i)] = plan->cells[static_cast<std::size_t>(i)].occupied ? 1 : 0;
    }
    const std::vector<std::pair<int, std::vector<std::uint8_t>>> expectedOccupancies{ { 23, occupied } };
    CHECK(actualDigest == chessBeveSha256("KYS_CHESS_BIOME_KIT_OCCUPANCY", baseDigest, expectedOccupancies));
}

TEST_CASE("Dim courtyards light only continuous rear walls facing an open paved floor", "[chess][biome_kit]")
{
    using enum BiomeThemeOverride;
    auto field = makeEmptyBattlefield(5);
    for (int y = 20; y <= 30; ++y)
    {
        setBldg(field, 20, y, 872);
        setEarth(field, 21, y, 10);
        setEarth(field, 22, y, 10);
        setBldg(field, 23, y, 872);
    }
    const auto sunny = resolveBattlefieldBiomeKit(field, SpringBamboo);
    CHECK(sunny->mountedLights.empty());
    for (auto theme : {None, JiangnanRiverside, SongshanAutumn, StarTerrace, SnowPeak, PalaceFinale, SanctumGauntlet})
    {
        const auto dim = resolveBattlefieldBiomeKit(field, theme);
        REQUIRE(dim->mountedLights.size() == 1);
        const auto& [p, spill] = dim->mountedLights.front();
        CHECK(p.x == 20);
        CHECK(p.y == 25);
        CHECK(spill.x == 1);
        CHECK(spill.y == 0);
        CHECK(std::ranges::equal(sunny->cells, dim->cells, {}, &BiomeKitCellLayers::occupied, &BiomeKitCellLayers::occupied));
    }
    setEarth(field, 22, 25, 0);
    CHECK(resolveBattlefieldBiomeKit(field, JiangnanRiverside)->mountedLights.empty());
}

TEST_CASE("BiomeKit resolves snow, cave, sect walls, Shaolin plaque, and Emei hall scenes",
    "[chess][biome_kit]")
{
    // Field 0: Snow Mountain Sect ground, evergreens, and snow boulders.
    {
        auto snow = makeEmptyBattlefield(0);
        setEarth(snow, 10, 10, 393);
        setBldg(snow, 10, 10, 1787);
        setBldg(snow, 11, 10, 1790);
        setBldg(snow, 12, 10, 1778);
        const auto plan = resolveBattlefieldBiomeKit(snow);
        REQUIRE(plan.has_value());
        CHECK(plan->at(10, 10).ground == BiomeKitSpriteRef{ BiomeKitPack::SnowMountain, SnowKitSprite::kGroundSnowBase + (10 % 4) + (10 % 4) * 4 });
        CHECK(plan->at(10, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::SnowMountain, SnowKitSprite::kTreeSpruce });
        CHECK(plan->at(11, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::SnowMountain, SnowKitSprite::kBoulderLargeFlip });
        CHECK(plan->at(12, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::SnowMountain, SnowKitSprite::kBoulderSmall });
        CHECK(plan->at(10, 10).occupied);
        const auto autumn = resolveBattlefieldBiomeKit(snow, BiomeThemeOverride::SongshanAutumn);
        CHECK(autumn->at(10, 10).ground == BiomeKitSpriteRef{BiomeKitPack::MountainSect, SectKitSprite::kGroundLoamBase + 10});
        CHECK(autumn->at(11, 10).foregroundPrimary.pack == BiomeKitPack::SharedNature);
        CHECK(autumn->at(12, 10).foregroundPrimary.pack == BiomeKitPack::SharedNature);
        CHECK(std::ranges::equal(autumn->cells, plan->cells, {}, &BiomeKitCellLayers::occupied, &BiomeKitCellLayers::occupied));
    }

    // Field 16: Treasure Cavern basalt floor, cliff autotiling, interior obsidian cap, and void rock occupancy.
    {
        auto cave = makeEmptyBattlefield(16);
        for (int y = 10; y <= 14; ++y)
        {
            for (int x = 10; x <= 14; ++x)
            {
                setEarth(cave, x, y, 683);
            }
        }
        // Surround (12, 12) with 3x3 cave rock (1941), leaving (13, 13) as an empty void cell (e==0, b==0).
        for (int y = 11; y <= 13; ++y)
        {
            for (int x = 11; x <= 13; ++x)
            {
                if (x == 13 && y == 13)
                {
                    setEarth(cave, x, y, 0);
                }
                else
                {
                    setBldg(cave, x, y, 1941);
                }
            }
        }
        const auto plan = resolveBattlefieldBiomeKit(cave);
        REQUIRE(plan.has_value());
        const BattlefieldData terrain(&cave);
        // Walkable cavern floor at (10, 10).
        CHECK(plan->at(10, 10).ground.pack == BiomeKitPack::MountainCave);
        CHECK_FALSE(plan->at(10, 10).occupied);
        CHECK(terrain.canWalk(10, 10));
        // Fully enclosed center (12, 12) uses 4x4 periodic obsidian cap (bitmask 15).
        CHECK(plan->at(12, 12).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kCaveCapBase + (12 % 4) + (12 % 4) * 4 });
        // North edge (12, 11) connects E(2)+S(4)+W(8) = 14 cliff block.
        CHECK(plan->at(12, 11).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kCaveCliffBase + 14 });
        // Void cell (13, 13) fills as cave rock and blocks movement.
        CHECK(plan->at(13, 13).foregroundPrimary.pack == BiomeKitPack::MountainCave);
        CHECK(plan->at(13, 13).ground.valid());
        CHECK(plan->at(13, 13).occupied);
        CHECK_FALSE(terrain.canWalk(13, 13));
    }

    // Field 8: Shaolin temple flagstone courtyard, outer loam/grass transition, bronze cauldron, ginkgo, vermilion wall & plaque.
    {
        auto shaolin = makeEmptyBattlefield(8);
        // Inside Shaolin courtyard rectangle x=[14..43], y=[15..44] (excluding outer gate lawn x>37 && y>36) -> TempleStone.
        setEarth(shaolin, 25, 25, 10);
        // Outside courtyard rectangle (y=46..48) -> grass/loam transitions still resolve cleanly.
        setEarth(shaolin, 20, 46, 76);
        setEarth(shaolin, 19, 47, 50);
        setEarth(shaolin, 20, 47, 50);
        setEarth(shaolin, 21, 47, 50);
        setEarth(shaolin, 19, 48, 50);
        setEarth(shaolin, 20, 48, 50);
        setEarth(shaolin, 21, 48, 50);
        setBldg(shaolin, 37, 40, 2187);
        setBldg(shaolin, 37, 41, 2186);
        setBldg(shaolin, 37, 42, 2185);
        setBldg(shaolin, 30, 30, 1487);    // Bronze incense cauldron
        setBldg(shaolin, 31, 30, 1400);    // Golden ginkgo (31*5+30*7 = 365 % 3 == 2 != 0)
        const auto plan = resolveBattlefieldBiomeKit(shaolin);
        REQUIRE(plan.has_value());
        CHECK(plan->at(25, 25).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundTempleStoneBase + (25 % 4) + (25 % 4) * 4 });
        CHECK(plan->at(20, 47).ground.pack == BiomeKitPack::MountainSect);
        // Straight S loam border on grass (20,46): q=(0,0,1,1), code=36, shared parity (20+46+1)&1 == 1 -> alt S.
        CHECK(plan->at(20, 46).groundOverlay == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kLoamOnGrassStraightAltBase + 2 });
        CHECK(plan->at(20, 47).groundOverlay == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGrassOnLoamStraightAltBase + 0 });
        CHECK(plan->at(37, 41).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kShaolinWallBase + 5 });
        CHECK(plan->at(37, 41).foregroundSecondary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kShaolinPlaque });
        CHECK_FALSE(plan->at(37, 40).foregroundSecondary.valid());
        CHECK(plan->at(30, 30).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kBronzeCauldron });
        CHECK(plan->at(31, 30).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kTreeGinkgoFlip });
    }

    // Field 20: Emei stone-hall pillar binding, X-axis 2x1 hall throne/tables, and meditation cushion.
    {
        auto emei = makeEmptyBattlefield(20);
        setEarth(emei, 25, 25, 565);
        setBldg(emei, 25, 25, 2121);
        setBldg(emei, 26, 25, 976);
        setBldg(emei, 27, 25, 1458);
        setBldg(emei, 28, 22, 1375);
        setBldg(emei, 29, 22, 1376);
        setBldg(emei, 31, 22, 1327);
        setBldg(emei, 32, 22, 1328);
        const auto plan = resolveBattlefieldBiomeKit(emei);
        REQUIRE(plan.has_value());
        CHECK(plan->at(25, 25).ground.pack == BiomeKitPack::PalaceEstate);
        CHECK(plan->at(26, 25).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kStoneHallWallBase + 8 });
        CHECK(plan->at(26, 25).foregroundSecondary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kWallFinial });
        CHECK(plan->at(27, 25).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kMeditationCushion });
        CHECK(plan->at(28, 22).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kTeaTableXBack });
        CHECK(plan->at(29, 22).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kTeaTableXFront });
        CHECK(plan->at(31, 22).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kThroneXBack });
        CHECK(plan->at(32, 22).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kThroneXFront });
    }

    // Fields 4, 5, 10, 21: Differentiated courtyards, wood fence, walls, training dummy, and PvP two-tone stage.
    {
        auto yard = makeEmptyBattlefield(4);
        setBldg(yard, 10, 10, 1429);
        setBldg(yard, 11, 10, 1430);
        setBldg(yard, 25, 25, 1495);    // Martial training dummy
        const auto p4 = resolveBattlefieldBiomeKit(yard);
        REQUIRE(p4.has_value());
        CHECK(p4->at(10, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kWoodFenceBase + 2 });
        CHECK(p4->at(25, 25).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kTrainingDummy });

        auto kongtong = makeEmptyBattlefield(5);
        setEarth(kongtong, 25, 25, 10);
        setBldg(kongtong, 10, 10, 872);
        const auto p5 = resolveBattlefieldBiomeKit(kongtong);
        REQUIRE(p5.has_value());
        CHECK(p5->at(25, 25).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase + (25 % 4) + (25 % 4) * 4 });
        CHECK(p5->at(10, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kWhiteWallBase });

        auto taishan = makeEmptyBattlefield(10);
        setEarth(taishan, 25, 25, 10);
        setBldg(taishan, 10, 10, 809);
        const auto p10 = resolveBattlefieldBiomeKit(taishan);
        REQUIRE(p10.has_value());
        CHECK(p10->at(25, 25).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundGraniteRidgeBase + (25 % 4) + (25 % 4) * 4 });
        CHECK(p10->at(10, 10).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kTerracottaWallBase });

        auto leitai = makeEmptyBattlefield(21);
        setEarth(leitai, 25, 25, 515);    // Inside tournament stage (21..40, 21..38) -> TempleStone
        setEarth(leitai, 18, 18, 515);    // Outside stage -> Bluestone
        setBldg(leitai, 25, 21, 1310);    // Martial war banner
        const auto p21 = resolveBattlefieldBiomeKit(leitai);
        REQUIRE(p21.has_value());
        CHECK(p21->at(25, 25).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundTempleStoneBase + (25 % 4) + (25 % 4) * 4 });
        CHECK(p21->at(18, 18).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase + (18 % 4) + (18 % 4) * 4 });
        CHECK(p21->at(25, 21).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kWarBanner });
    }

    // SubMap 53 (Leigu Bamboo Hermitage): slate interior vs wood veranda, bamboo walls, SW chairs, Go table, events & deco.
    {
        CHECK(hasBiomeKitSubMap(53));
        CHECK_FALSE(hasBiomeKitSubMap(0));
        const auto packs53 = requiredBiomeKitPacksForSubMap(53);
        REQUIRE(packs53.size() == 4);
        CHECK(packs53[0] == BiomeKitPack::PalaceEstate);
        CHECK(packs53[1] == BiomeKitPack::SharedNature);
        CHECK(packs53[2] == BiomeKitPack::MountainSect);
        CHECK(packs53[3] == BiomeKitPack::ChessHubs);

        std::vector<std::int16_t> earth(kCells, 0);
        std::vector<std::int16_t> bldg(kCells, 0);
        std::vector<std::int16_t> deco(kCells, 0);
        auto setE = [&](int x, int y, int t) { earth[static_cast<std::size_t>(y * kGrid + x)] = static_cast<std::int16_t>(t * 2); };
        auto setB = [&](int x, int y, int t) { bldg[static_cast<std::size_t>(y * kGrid + x)] = static_cast<std::int16_t>(t * 2); };
        auto setD = [&](int x, int y, int t) { deco[static_cast<std::size_t>(y * kGrid + x)] = static_cast<std::int16_t>(t * 2); };

        setE(20, 20, 569);    // Interior room -> cool slate flagstones
        setE(20, 25, 569);    // Outer veranda -> warm cedar wood planks
        setB(20, 15, 748);    // Bamboo wall
        setB(21, 15, 754);    // Bamboo window EW
        setB(22, 15, 763);    // Bamboo door EW
        setB(16, 25, 1429);   // Porch wood fence connecting north to bamboo wall (16,24)
        setB(16, 24, 748);
        setB(25, 16, 1337);   // Sitting-room armchair facing SW against NE wall
        setB(15, 29, 1773);   // Stone Go table anchor
        setB(16, 28, 1774);   // Suppressed right half of Go table under Su Xinghe
        setD(22, 16, 2441);   // Celadon bamboo vase decoration

        const auto plan53 = resolveSubMapBiomeKit(53, earth, bldg, deco);
        REQUIRE(plan53.has_value());
        CHECK(plan53->at(20, 20).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundBluestoneBase + (20 % 4) + (20 % 4) * 4 });
        CHECK(plan53->at(20, 25).ground == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kGroundWoodPlankBase + (20 % 4) + (25 % 4) * 4 });
        CHECK(plan53->at(20, 15).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kBambooWallBase + 2 });
        CHECK(plan53->at(21, 15).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kBambooWallWindowEw });
        CHECK(plan53->at(22, 15).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kBambooDoorEw });
        CHECK(plan53->at(16, 25).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kWoodFenceBase + 1 });
        CHECK(plan53->at(25, 16).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kArmchairSw });
        CHECK(plan53->at(15, 29).foregroundPrimary == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kStoneGoTable });
        CHECK_FALSE(plan53->at(16, 28).foregroundPrimary.valid());
        CHECK(plan53->at(22, 16).decoration == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kCeladonBambooVase });

        CHECK(resolveSubMapEventBiomeKitSprite(53, 3170) == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kSuXinghe });
        CHECK(resolveSubMapEventBiomeKitSprite(53, 1233) == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kCottageCabinetClosed });
        CHECK(resolveSubMapEventBiomeKitSprite(53, 1234) == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kCottageCabinetOpen });
        CHECK_FALSE(resolveSubMapEventBiomeKitSprite(0, 3170).valid());

        // SubMap 53 bamboo grove distributes across all 7 tall emerald bamboo variants (67 and 256..261).
        std::vector<int> seenBamboo;
        for (int x = 10; x < 30; ++x)
        {
            setB(x, 12, 1813 + (x % 3));
        }
        const auto bambooPlan = resolveSubMapBiomeKit(53, earth, bldg, deco);
        REQUIRE(bambooPlan.has_value());
        for (int x = 10; x < 30; ++x)
        {
            const auto ref = bambooPlan->at(x, 12).foregroundPrimary;
            CHECK(ref.pack == BiomeKitPack::SharedNature);
            const bool isBambooId = (ref.spriteId == NatureKitSprite::kTreeBamboo)
                || (ref.spriteId >= NatureKitSprite::kTreeBambooArch && ref.spriteId <= NatureKitSprite::kTreeBambooBushFlip);
            CHECK(isBambooId);
            if (std::ranges::find(seenBamboo, ref.spriteId) == seenBamboo.end())
            {
                seenBamboo.push_back(ref.spriteId);
            }
        }
        CHECK(seenBamboo.size() == 7);
    }

    // Field 16: Paper 2.5D treats both authored cave rocks and void-filled cave rock cells as 84-unit Paper walls.
    {
        auto cave = makeEmptyBattlefield(16);
        setEarth(cave, 30, 30, 1859);    // Walkable cavern floor
        setBldg(cave, 31, 30, 1941);     // Authored cave rock
        // (29, 30) left empty (e == 0 && b == 0) -> void-filled cave rock
        const auto plan = resolveBattlefieldBiomeKit(cave);
        REQUIRE(plan.has_value());
        CHECK_FALSE(BattleSceneRenderMath::isBiomeKitCaveRock(plan->at(30, 30)));
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&plan->at(30, 30)) == 0.0f);
        CHECK(BattleSceneRenderMath::isBiomeKitCaveRock(plan->at(31, 30)));
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&plan->at(31, 30)) == 84.0f);
        CHECK(plan->at(31, 30).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kPaperCaveCliffSide });
        CHECK(plan->at(31, 30).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kPaperCaveCap });
        CHECK(BattleSceneRenderMath::isBiomeKitCaveRock(plan->at(29, 30)));
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&plan->at(29, 30)) == 84.0f);

        // Half-cell cave cliff corners for (17,18) align its east face strictly to grid X = 17.5,
        // matching battleIsometricGridPosition rounding so walkable (18,18) center stays outside the cliff.
        const auto corners = BattleSceneRenderMath::paperCaveCellCorners(17, 18, 64, 36.0f);
        const Pointf eastMid = (corners[1] + corners[2]) * 0.5f;
        const Pointf insideRock{ eastMid.x - 1.0f, eastMid.y - 1.0f, 0.0f };
        const Pointf insideFloor{ eastMid.x + 1.0f, eastMid.y + 1.0f, 0.0f };
        const Point rockCell = KysChess::Battle::battleIsometricGridPosition(insideRock, 64, 36.0);
        const Point floorCell = KysChess::Battle::battleIsometricGridPosition(insideFloor, 64, 36.0);
        CHECK(rockCell.x == 17);
        CHECK(rockCell.y == 18);
        CHECK(floorCell.x == 18);
        CHECK(floorCell.y == 18);
    }

    // All BiomeKit wall types expose semantic Paper 2.5D wall faces, caps, attachments, and heights without legacy tile lookup.
    {
        auto palace = makeEmptyBattlefield(23);
        setBldg(palace, 10, 10, 915);     // Interior wall
        setBldg(palace, 11, 10, 979);     // Tall corner pillar (84)
        setBldg(palace, 12, 10, 1134);    // Interior door
        setBldg(palace, 10, 14, 1414);    // Stone balustrade
        const auto pPlan = resolveBattlefieldBiomeKit(palace);
        REQUIRE(pPlan.has_value());
        CHECK(pPlan->at(10, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperIntWallSide });
        CHECK(pPlan->at(10, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperIntWallCap });
        CHECK_FALSE(pPlan->at(10, 10).paperWallCapProp.valid());
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&pPlan->at(10, 10)) == 80.0f);
        CHECK(pPlan->at(11, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarSide });
        CHECK(pPlan->at(11, 10).paperWallCapProp == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarFinial });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&pPlan->at(11, 10)) == 84.0f);
        CHECK(pPlan->at(12, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperIntDoorSide });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&pPlan->at(12, 10)) == 80.0f);
        CHECK(pPlan->at(10, 14).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperBalustradeSide });
        CHECK(pPlan->at(10, 14).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperBalustradeCap });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&pPlan->at(10, 14)) == 36.0f);

        auto sect = makeEmptyBattlefield(20);
        setBldg(sect, 10, 10, 872);     // WhiteWall
        setBldg(sect, 12, 10, 2186);    // ShaolinWall with plaque
        setBldg(sect, 14, 10, 809);     // TerracottaWall
        setBldg(sect, 16, 10, 2121);    // StoneHallWall
        setBldg(sect, 17, 10, 974);     // Flush-height Field 20 pillar (80)
        setBldg(sect, 18, 10, 975);     // Flush-height Field 20 pillar (80)
        setBldg(sect, 20, 10, 1430);    // WoodFence
        const auto sPlan = resolveBattlefieldBiomeKit(sect);
        REQUIRE(sPlan.has_value());
        CHECK(sPlan->at(10, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperWhiteWallSide });
        CHECK(sPlan->at(10, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperWhiteWallCap });
        CHECK(sPlan->at(12, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperShaolinWallSide });
        CHECK(sPlan->at(12, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperShaolinWallCap });
        CHECK(sPlan->at(12, 10).paperWallEastOverlay == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperShaolinPlaque });
        CHECK(sPlan->at(14, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperTerracottaWallSide });
        CHECK(sPlan->at(14, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperTerracottaWallCap });
        CHECK(sPlan->at(16, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperStoneHallWallSide });
        CHECK(sPlan->at(16, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperStoneHallWallCap });
        // Pillars 974 and 975 preserve their historical 80-unit height while using the pillar material and cap finial.
        CHECK(sPlan->at(17, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarSide });
        CHECK(sPlan->at(17, 10).paperWallCapProp == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarFinial });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&sPlan->at(17, 10)) == 80.0f);
        CHECK(sPlan->at(18, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarSide });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&sPlan->at(18, 10)) == 80.0f);
        CHECK(sPlan->at(20, 10).paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperWoodFenceSide });
        CHECK(sPlan->at(20, 10).paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperWoodFenceCap });
        CHECK(BattleSceneRenderMath::paperCellWallHeight(&sPlan->at(20, 10)) == 36.0f);

        // Field 8 Shaolin Temple plaque at (37, 41) attaches to the East wall face in Paper 2.5D.
        auto shaolin = makeEmptyBattlefield(8);
        setBldg(shaolin, 37, 40, 2187);
        setBldg(shaolin, 37, 41, 2186);
        const auto shaolinPlan = resolveBattlefieldBiomeKit(shaolin);
        REQUIRE(shaolinPlan.has_value());
        CHECK(shaolinPlan->at(37, 41).paperWallEastOverlay == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kPaperShaolinPlaque });
        CHECK_FALSE(shaolinPlan->at(37, 40).paperWallEastOverlay.valid());
    }
}
