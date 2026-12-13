#include "BattleSceneRenderMath.h"
#include "BiomeKit.h"
#include "ChessProceduralArenaGenerator.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <set>

using namespace KysChess;

namespace
{

void verifyArenaInvariants(const ProceduralArenaResult& arena, int expectedAllies, int expectedEnemies)
{
    constexpr int kGrid = ChessProceduralArenaGenerator::kGridSize;
    constexpr int kCells = ChessProceduralArenaGenerator::kCellCount;

    REQUIRE(arena.battlefield.layers.size() == static_cast<std::size_t>(kCells * 2));
    REQUIRE(arena.semanticGrid.size() == static_cast<std::size_t>(kCells));
    REQUIRE(arena.occupiedGrid.size() == static_cast<std::size_t>(kCells));
    REQUIRE(static_cast<int>(arena.allySpawns.size()) == expectedAllies);
    REQUIRE(static_cast<int>(arena.enemySpawns.size()) == expectedEnemies);
    REQUIRE(ChessProceduralArenaGenerator::areAllSpawnsConnected(arena));

    std::set<std::pair<int, int>> occupiedSpawns;
    auto checkSpawn = [&](const Point& p)
    {
        REQUIRE(p.x >= 0);
        REQUIRE(p.x < kGrid);
        REQUIRE(p.y >= 0);
        REQUIRE(p.y < kGrid);
        const int idx = p.y * kGrid + p.x;
        // Spawns must never land on walls or props (e.g. heroes standing on chairs)
        CHECK(arena.battlefield.layers[kCells + idx] == 0);
        CHECK(arena.occupiedGrid[idx] == 0);
        CHECK(arena.semanticGrid[idx] != ProceduralCellRole::WallStructure);
        CHECK(arena.semanticGrid[idx] != ProceduralCellRole::PropFootprint);
        CHECK(occupiedSpawns.insert({ p.x, p.y }).second);
    };
    for (const Point p : arena.allySpawns) checkSpawn(p);
    for (const Point p : arena.enemySpawns) checkSpawn(p);

    // Props must never invade protected combat lanes, and every footprint cell must be marked occupied.
    for (const auto& prop : arena.props)
    {
        REQUIRE(prop.x >= 0);
        REQUIRE(prop.x + prop.footprintW <= kGrid);
        REQUIRE(prop.y >= 0);
        REQUIRE(prop.y + prop.footprintH <= kGrid);
        const int anchorIdx = prop.y * kGrid + prop.x;
        CHECK(arena.battlefield.layers[kCells + anchorIdx] == prop.tileId * 2);
        for (int dy = 0; dy < prop.footprintH; ++dy)
        {
            for (int dx = 0; dx < prop.footprintW; ++dx)
            {
                const int fx = prop.x + dx;
                const int fy = prop.y + dy;
                const int idx = fy * kGrid + fx;
                CHECK(arena.semanticGrid[idx] == ProceduralCellRole::PropFootprint);
                CHECK(arena.occupiedGrid[idx] == 1);
                CHECK(occupiedSpawns.find({ fx, fy }) == occupiedSpawns.end());
            }
        }
    }
}

}    // namespace

TEST_CASE("Procedural PalaceCourtyard arenas are deterministic, varied, and satisfy spawn/prop invariants",
    "[chess][procedural_arena]")
{
    std::set<std::vector<std::int16_t>> distinctLayouts;
    for (std::uint64_t seed = 1; seed <= 30; ++seed)
    {
        const ProceduralArenaRequest req{
            .seed = seed,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 900,
            .allySlots = 11,
            .enemySlots = 15,
        };
        const auto a = ChessProceduralArenaGenerator::generate(req);
        const auto b = ChessProceduralArenaGenerator::generate(req);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(a->battlefield == b->battlefield);
        REQUIRE(a->allySpawns.size() == b->allySpawns.size());
        for (std::size_t i = 0; i < a->allySpawns.size(); ++i)
        {
            CHECK(a->allySpawns[i].x == b->allySpawns[i].x);
            CHECK(a->allySpawns[i].y == b->allySpawns[i].y);
        }
        REQUIRE(a->enemySpawns.size() == b->enemySpawns.size());
        for (std::size_t i = 0; i < a->enemySpawns.size(); ++i)
        {
            CHECK(a->enemySpawns[i].x == b->enemySpawns[i].x);
            CHECK(a->enemySpawns[i].y == b->enemySpawns[i].y);
        }
        verifyArenaInvariants(*a, 11, 15);
        CHECK_FALSE(a->props.empty());
        distinctLayouts.insert(a->battlefield.layers);
    }
    CHECK(distinctLayouts.size() > 10);
}

TEST_CASE("Procedural MountainCave arenas stay fully connected with clear spawns across seeds",
    "[chess][procedural_arena]")
{
    std::set<std::vector<std::int16_t>> distinctLayouts;
    for (std::uint64_t seed = 1; seed <= 30; ++seed)
    {
        const ProceduralArenaRequest req{
            .seed = seed,
            .biome = ProceduralArenaBiome::MountainCave,
            .battlefieldId = 901,
            .allySlots = 11,
            .enemySlots = 15,
        };
        const auto a = ChessProceduralArenaGenerator::generate(req);
        const auto b = ChessProceduralArenaGenerator::generate(req);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(a->battlefield == b->battlefield);
        verifyArenaInvariants(*a, 11, 15);
        using enum BiomeThemeOverride;
        for (const auto theme : {JiangnanRiverside, StarTerrace, SanctumGauntlet})
        {
            CAPTURE(seed, theme);
            const auto plan = resolveBattlefieldBiomeKit(a->battlefield, theme);
            REQUIRE(plan);
            CHECK(std::ranges::equal(plan->cells, a->occupiedGrid, {}, &BiomeKitCellLayers::occupied,
                [](std::uint8_t occupied) { return occupied != 0; }));
            const int side = theme == SanctumGauntlet ? CaveKitSprite::kSanctumBasalt : CaveKitSprite::kPaperCaveCliffSide;
            CHECK(std::ranges::all_of(plan->cells, [&](const auto& cell) {
                return !BattleSceneRenderMath::isBiomeKitCaveRock(cell)
                    || cell.paperWallSide == BiomeKitSpriteRef{BiomeKitPack::MountainCave, side};
            }));
            if (theme == SanctumGauntlet) CHECK(plan->mountedLights.empty());
            for (const auto& light : plan->mountedLights)
            {
                const auto& wall = plan->at(light.cell.x, light.cell.y);
                CHECK(BattleSceneRenderMath::isBiomeKitCaveRock(wall));
                CHECK(wall.caveLightEdge == (light.spill.x ? 1 : 2));
                CHECK(wall.caveLightOffset == 0);
                for (const int i : {-1, 1})
                {
                    const auto& neighbor = plan->at(light.cell.x - i * light.spill.y, light.cell.y + i * light.spill.x);
                    CHECK(neighbor.caveLightEdge == wall.caveLightEdge);
                    CHECK(neighbor.caveLightOffset == i);
                }
                CHECK_FALSE(plan->at(light.cell.x + light.spill.x, light.cell.y + light.spill.y).occupied);
            }
            for (auto cell : plan->caveChambers)
            {
                CHECK(theme == JiangnanRiverside);
                for (int j = -2; j <= 2; ++j)
                    for (int i = -2; i <= 2; ++i)
                        CHECK_FALSE(plan->at(cell.x + i, cell.y + j).occupied);
            }
            if (theme == StarTerrace)
            {
                using namespace ChessHubKitSprite;
                std::set<int> chart;
                for (const auto& cell : plan->cells)
                    if (cell.ground.pack == BiomeKitPack::ChessHubs && cell.ground.spriteId >= kStarChart
                        && cell.ground.spriteId < kStarChart + 64)
                    {
                        CHECK_FALSE(cell.occupied);
                        chart.insert(cell.ground.spriteId);
                    }
                CHECK((chart.empty() || chart.size() == 64));
            }
        }
        distinctLayouts.insert(a->battlefield.layers);
    }
    CHECK(distinctLayouts.size() > 10);
}

TEST_CASE("Procedural arena generator honors exact spawn boundaries and fails on invalid or over-capacity counts",
    "[chess][procedural_arena]")
{
    for (const auto biome : { ProceduralArenaBiome::PalaceCourtyard, ProceduralArenaBiome::MountainCave })
    {
        const auto zeroZero = ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 0,
            .enemySlots = 0,
        });
        REQUIRE(zeroZero.has_value());
        verifyArenaInvariants(*zeroZero, 0, 0);

        const auto zeroAllies = ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 0,
            .enemySlots = 4,
        });
        REQUIRE(zeroAllies.has_value());
        verifyArenaInvariants(*zeroAllies, 0, 4);

        const auto zeroEnemies = ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 4,
            .enemySlots = 0,
        });
        REQUIRE(zeroEnemies.has_value());
        verifyArenaInvariants(*zeroEnemies, 4, 0);

        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = -1,
            .enemySlots = 4,
        }).has_value());

        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 4,
            .enemySlots = -2,
        }).has_value());

        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 500,
            .enemySlots = 4,
        }).has_value());

        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 7,
            .biome = biome,
            .battlefieldId = 902,
            .allySlots = 4,
            .enemySlots = 500,
        }).has_value());
    }

    auto distinctRowCount = [](const std::vector<Point>& spawns)
    {
        std::set<int> rows;
        for (const Point p : spawns) rows.insert(p.y);
        return rows.size();
    };

    // Exercise exact capacity and capacity+1 on fixed ground-truth zones for both height parities:
    // - Even-height zone (seed 3): 6 rows x 4 columns = 24 slots per side.
    {
        const auto evenCap = ChessProceduralArenaGenerator::generate({
            .seed = 3,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 903,
            .allySlots = 24,
            .enemySlots = 24,
        });
        REQUIRE(evenCap.has_value());
        verifyArenaInvariants(*evenCap, 24, 24);
        CHECK(distinctRowCount(evenCap->allySpawns) == 6);
        CHECK(distinctRowCount(evenCap->enemySpawns) == 6);
        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 3,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 903,
            .allySlots = 25,
            .enemySlots = 24,
        }).has_value());
        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 3,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 903,
            .allySlots = 24,
            .enemySlots = 25,
        }).has_value());
    }

    // - Odd-height zone (seed 2): 7 rows x 5 columns = 35 slots per side.
    {
        const auto oddCap = ChessProceduralArenaGenerator::generate({
            .seed = 2,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 904,
            .allySlots = 35,
            .enemySlots = 35,
        });
        REQUIRE(oddCap.has_value());
        verifyArenaInvariants(*oddCap, 35, 35);
        CHECK(distinctRowCount(oddCap->allySpawns) == 7);
        CHECK(distinctRowCount(oddCap->enemySpawns) == 7);
        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 2,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 904,
            .allySlots = 36,
            .enemySlots = 35,
        }).has_value());
        CHECK_FALSE(ChessProceduralArenaGenerator::generate({
            .seed = 2,
            .biome = ProceduralArenaBiome::PalaceCourtyard,
            .battlefieldId = 904,
            .allySlots = 35,
            .enemySlots = 36,
        }).has_value());
    }
}

TEST_CASE("Procedural arenas resolve through BiomeKit for both Classic and Paper 2.5D",
    "[battle][scene_render_math][paper][biome_kit]")
{
    const auto palace = ChessProceduralArenaGenerator::generate({
        .seed = 42,
        .biome = ProceduralArenaBiome::PalaceCourtyard,
        .battlefieldId = 900,
        .allySlots = 11,
        .enemySlots = 15,
    });
    REQUIRE(palace.has_value());
    CHECK(hasBiomeKitBattlefield(palace->battlefield));
    const auto palacePlan = resolveBattlefieldBiomeKit(palace->battlefield);
    REQUIRE(palacePlan.has_value());
    bool sawWall = false;
    bool sawPillar = false;
    bool sawBalustrade = false;
    bool sawProp = false;
    for (int y = 0; y < 64; ++y)
    {
        for (int x = 0; x < 64; ++x)
        {
            const auto& cell = palacePlan->at(x, y);
            CHECK(cell.ground.valid());
            const float h = BattleSceneRenderMath::paperCellWallHeight(&cell);
            if (h == 80.0f && cell.paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperIntWallSide }) sawWall = true;
            if (h == 84.0f && cell.paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperPillarSide }) sawPillar = true;
            if (h == 36.0f && cell.paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::PalaceEstate, PalaceKitSprite::kPaperBalustradeSide }) sawBalustrade = true;
            if (h == 0.0f && cell.foregroundPrimary.valid()) sawProp = true;
        }
    }
    CHECK(sawWall);
    CHECK(sawPillar);
    CHECK(sawBalustrade);
    CHECK(sawProp);

    const auto cave = ChessProceduralArenaGenerator::generate({
        .seed = 99,
        .biome = ProceduralArenaBiome::MountainCave,
        .battlefieldId = 901,
        .allySlots = 11,
        .enemySlots = 15,
    });
    REQUIRE(cave.has_value());
    CHECK(hasBiomeKitBattlefield(cave->battlefield));
    const auto cavePlan = resolveBattlefieldBiomeKit(cave->battlefield);
    REQUIRE(cavePlan.has_value());
    bool sawCaveWall = false;
    bool sawCaveBoulder = false;
    for (int y = 0; y < 64; ++y)
    {
        for (int x = 0; x < 64; ++x)
        {
            const auto& cell = cavePlan->at(x, y);
            CHECK(cell.ground.valid());
            if (BattleSceneRenderMath::isBiomeKitCaveRock(cell))
            {
                CHECK(BattleSceneRenderMath::paperCellWallHeight(&cell) == 84.0f);
                CHECK(cell.paperWallSide == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kPaperCaveCliffSide });
                CHECK(cell.paperWallCap == BiomeKitSpriteRef{ BiomeKitPack::MountainCave, CaveKitSprite::kPaperCaveCap });
                sawCaveWall = true;
            }
            else if (cell.foregroundPrimary.valid())
            {
                CHECK(cell.foregroundPrimary.pack == BiomeKitPack::SharedNature);
                sawCaveBoulder = true;
            }
        }
    }
    CHECK(sawCaveWall);
    CHECK(sawCaveBoulder);

    const auto fullWall = BattleSceneRenderMath::computePaperWallEdgeSlice(0.0f, 80.0f, 256.0f);
    CHECK(fullWall.bottomZ == 0.0f);
    CHECK(fullWall.topZ == 80.0f);
    CHECK(fullWall.sortZ == 40.0f);
    CHECK(fullWall.uvTopY == 0.0f);
    CHECK(fullWall.uvBottomY == Catch::Approx(256.0f));

    // An 80-unit wall next to a 36-unit balustrade exposes only z in [36, 80] and top 44/80 of texture height.
    const auto aboveBalustrade = BattleSceneRenderMath::computePaperWallEdgeSlice(36.0f, 80.0f, 256.0f);
    CHECK(aboveBalustrade.bottomZ == 36.0f);
    CHECK(aboveBalustrade.topZ == 80.0f);
    CHECK(aboveBalustrade.sortZ == 58.0f);
    CHECK(aboveBalustrade.uvTopY == 0.0f);
    CHECK(aboveBalustrade.uvBottomY == Catch::Approx(256.0f * (44.0f / 80.0f)));

    // An 84-unit corner pillar next to an 80-unit wall exposes only the top 4-unit crown.
    const auto pillarCrown = BattleSceneRenderMath::computePaperWallEdgeSlice(80.0f, 84.0f, 256.0f);
    CHECK(pillarCrown.bottomZ == 80.0f);
    CHECK(pillarCrown.topZ == 84.0f);
    CHECK(pillarCrown.sortZ == 82.0f);
    CHECK(pillarCrown.uvBottomY == Catch::Approx(256.0f * (4.0f / 84.0f)));
}

TEST_CASE("Procedural arena connectivity enforces non-anchor multi-tile occupancy cells",
    "[chess][procedural_arena]")
{
    constexpr int kGrid = ChessProceduralArenaGenerator::kGridSize;
    constexpr int kCells = ChessProceduralArenaGenerator::kCellCount;

    ProceduralArenaResult synthetic;
    synthetic.battlefield.id = 999;
    synthetic.battlefield.layers.assign(static_cast<std::size_t>(kCells * 2), 0);
    synthetic.semanticGrid.assign(static_cast<std::size_t>(kCells), ProceduralCellRole::WallStructure);
    synthetic.occupiedGrid.assign(static_cast<std::size_t>(kCells), 1);

    // Fill the whole grid with walls, then carve a 1-tile corridor along y = 20 from x = 10 to x = 20.
    for (int i = 0; i < kCells; ++i)
    {
        synthetic.battlefield.layers[i] = 35 * 2;
        synthetic.battlefield.layers[kCells + i] = 902 * 2;
    }
    for (int x = 10; x <= 20; ++x)
    {
        const int idx = 20 * kGrid + x;
        synthetic.battlefield.layers[kCells + idx] = 0;
        synthetic.semanticGrid[idx] = ProceduralCellRole::CombatLane;
        synthetic.occupiedGrid[idx] = 0;
    }
    synthetic.allySpawns = { { 10, 20 } };
    synthetic.enemySpawns = { { 20, 20 } };
    REQUIRE(ChessProceduralArenaGenerator::areAllSpawnsConnected(synthetic));

    // Place a 2x2 prop anchored off-corridor at (15, 19) whose non-anchor cell (15, 20) crosses the corridor.
    // The building layer remains 0 at (15, 20), so only occupiedGrid enforces the multi-tile footprint.
    synthetic.battlefield.layers[kCells + 19 * kGrid + 15] = 1380 * 2;
    synthetic.occupiedGrid[20 * kGrid + 15] = 1;
    synthetic.semanticGrid[20 * kGrid + 15] = ProceduralCellRole::PropFootprint;
    CHECK_FALSE(ChessProceduralArenaGenerator::areAllSpawnsConnected(synthetic));
}
