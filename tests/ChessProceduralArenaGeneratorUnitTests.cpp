#include "BattleSceneRenderMath.h"
#include "ChessProceduralArenaGenerator.h"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace KysChess;

namespace
{

void verifyArenaInvariants(const ProceduralArenaResult& arena, int minAllies, int minEnemies)
{
    constexpr int kGrid = ChessProceduralArenaGenerator::kGridSize;
    constexpr int kCells = ChessProceduralArenaGenerator::kCellCount;

    REQUIRE(arena.battlefield.layers.size() == static_cast<std::size_t>(kCells * 2));
    REQUIRE(arena.semanticGrid.size() == static_cast<std::size_t>(kCells));
    REQUIRE(static_cast<int>(arena.allySpawns.size()) >= minAllies);
    REQUIRE(static_cast<int>(arena.enemySpawns.size()) >= minEnemies);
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
        CHECK(arena.semanticGrid[idx] != ProceduralCellRole::WallStructure);
        CHECK(arena.semanticGrid[idx] != ProceduralCellRole::PropFootprint);
        CHECK(occupiedSpawns.insert({ p.x, p.y }).second);
    };
    for (const Point p : arena.allySpawns) checkSpawn(p);
    for (const Point p : arena.enemySpawns) checkSpawn(p);

    // Props must never invade protected combat lanes
    for (const auto& prop : arena.props)
    {
        REQUIRE(prop.x >= 0);
        REQUIRE(prop.x < kGrid);
        REQUIRE(prop.y >= 0);
        REQUIRE(prop.y < kGrid);
        const int idx = prop.y * kGrid + prop.x;
        CHECK(arena.semanticGrid[idx] == ProceduralCellRole::PropFootprint);
        CHECK(arena.battlefield.layers[kCells + idx] == prop.tileId * 2);
        CHECK(occupiedSpawns.find({ prop.x, prop.y }) == occupiedSpawns.end());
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
        REQUIRE(a.battlefield == b.battlefield);
        REQUIRE(a.allySpawns.size() == b.allySpawns.size());
        for (std::size_t i = 0; i < a.allySpawns.size(); ++i)
        {
            CHECK(a.allySpawns[i].x == b.allySpawns[i].x);
            CHECK(a.allySpawns[i].y == b.allySpawns[i].y);
        }
        REQUIRE(a.enemySpawns.size() == b.enemySpawns.size());
        for (std::size_t i = 0; i < a.enemySpawns.size(); ++i)
        {
            CHECK(a.enemySpawns[i].x == b.enemySpawns[i].x);
            CHECK(a.enemySpawns[i].y == b.enemySpawns[i].y);
        }
        verifyArenaInvariants(a, 11, 15);
        CHECK_FALSE(a.props.empty());
        distinctLayouts.insert(a.battlefield.layers);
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
        REQUIRE(a.battlefield == b.battlefield);
        verifyArenaInvariants(a, 11, 15);
        distinctLayouts.insert(a.battlefield.layers);
    }
    CHECK(distinctLayouts.size() > 10);
}

TEST_CASE("Paper 2.5D wall heights separate low stone balustrades from full walls and pillars",
    "[battle][scene_render_math][paper]")
{
    CHECK(BattleSceneRenderMath::isPaperWallTile(915));
    CHECK(BattleSceneRenderMath::paperWallHeight(915) == 80.0f);
    CHECK(BattleSceneRenderMath::isPaperWallTile(979));
    CHECK(BattleSceneRenderMath::paperWallHeight(979) == 84.0f);
    CHECK(BattleSceneRenderMath::isPaperWallTile(1414));
    CHECK(BattleSceneRenderMath::paperWallHeight(1414) == 36.0f);
}
