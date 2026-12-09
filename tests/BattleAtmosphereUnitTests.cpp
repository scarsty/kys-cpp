#include "BattleAtmosphere.h"
#include "BiomeKit.h"

#include <catch2/catch_test_macros.hpp>

using namespace KysChess;

TEST_CASE("BattleAtmosphere selects biome-appropriate lighting and weather profiles", "[chess][atmosphere]")
{
    const auto snow = BattleAtmosphere::profileForBattlefield(0);
    CHECK(snow.preset == BattleAtmospherePreset::SnowMountain);
    CHECK(snow.weather == BattleWeatherKind::SnowFlurries);
    CHECK(snow.particleCount == 52);
    CHECK(snow.enableCloudShadows);

    const auto cave = BattleAtmosphere::profileForBattlefield(16);
    CHECK(cave.preset == BattleAtmospherePreset::TreasureCavern);
    CHECK(cave.weather == BattleWeatherKind::CavernDust);
    CHECK_FALSE(cave.enableCloudShadows);
    CHECK(cave.enableCavernTorches);

    const auto emei = BattleAtmosphere::profileForBattlefield(20);
    CHECK(emei.preset == BattleAtmospherePreset::TempleHall);
    CHECK(emei.weather == BattleWeatherKind::TempleIncense);
    CHECK_FALSE(emei.enableCloudShadows);
    CHECK(emei.sunShaftCount == 4);

    const auto forest = BattleAtmosphere::profileForBattlefield(24);
    CHECK(forest.preset == BattleAtmospherePreset::ForestBreeze);
    CHECK(forest.weather == BattleWeatherKind::ForestLeaves);
    CHECK(forest.enableCloudShadows);

    const auto shaolin = BattleAtmosphere::profileForBattlefield(8);
    CHECK(shaolin.preset == BattleAtmospherePreset::SunlitCourtyard);
    CHECK(shaolin.enableCloudShadows);
    CHECK(shaolin.sunShaftCount == 3);
}

TEST_CASE("BattleAtmosphere builds bounded directional cast shadows and suppresses interior walls", "[chess][atmosphere]")
{
    ChessBattlefieldDefinition bf;
    bf.id = 8;
    bf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
    auto setBldg = [&](int x, int y, int tile) {
        bf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + x)] =
            static_cast<std::int16_t>(tile * 2);
    };

    // Solid 2x2 Shaolin wall block: (20,20) has walls on E (21,20) and S (20,21), so (20,20) suppresses its shadow,
    // while exposed edge walls emit shadows. Also add one tree at (24,24).
    setBldg(20, 20, 2186);
    setBldg(21, 20, 2186);
    setBldg(20, 21, 2186);
    setBldg(21, 21, 2186);
    setBldg(24, 24, 1400);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());
    const auto profile = BattleAtmosphere::profileForBattlefield(8);

    std::vector<BattleCastShadow> shadows;
    BattleAtmosphere::buildCastShadows(*plan, profile, Point{ 22, 22 }, 10, 10, shadows);
    // 3 exposed walls + 1 tree = 4 cast shadows (interior wall (20,20) suppressed).
    REQUIRE(shadows.size() == 4);

    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    BattleAtmosphere::appendCastShadowGeometry(shadows, profile, 0.0f, 0.0f, 0.0f, 0.0f, 4000.0f, 4000.0f, verts, indices);
    CHECK(verts.size() == 16);
    CHECK(indices.size() == 24);
}

TEST_CASE("BattleAtmosphere procedural textures and batched overlay geometry stay compact and valid", "[chess][atmosphere]")
{
    const auto shadowRgba = BattleAtmosphere::generateSoftShadowRgba();
    CHECK(shadowRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kShadowTextureSize * BattleAtmosphere::kShadowTextureSize * 4));
    // Center pixel is opaque soft peak; corner pixel is fully transparent.
    const int mid = (BattleAtmosphere::kShadowTextureSize / 2) * BattleAtmosphere::kShadowTextureSize + (BattleAtmosphere::kShadowTextureSize / 2);
    CHECK(shadowRgba[static_cast<std::size_t>(mid * 4 + 3)] > 240);
    CHECK(shadowRgba[3] == 0);

    const auto profile = BattleAtmosphere::profileForBattlefield(0);
    const auto cloudRgba = BattleAtmosphere::generateCloudShadowRgba(profile);
    CHECK(cloudRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kCloudTextureSize * BattleAtmosphere::kCloudTextureSize * 4));
    const auto shaftRgba = BattleAtmosphere::generateSunShaftRgba();
    CHECK(shaftRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kSunShaftTextureW * BattleAtmosphere::kSunShaftTextureH * 4));
    const auto atlasRgba = BattleAtmosphere::generateWeatherAtlasRgba();
    CHECK(atlasRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kWeatherAtlasW * BattleAtmosphere::kWeatherAtlasH * 4));

    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    BattleAtmosphere::appendCloudShadowGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 2.5f, verts, indices);
    CHECK_FALSE(indices.empty());
    CHECK(verts.size() <= 36);    // Compact tiled grid (at most 3x3 quads).

    verts.clear();
    indices.clear();
    BattleAtmosphere::appendSunShaftGeometry(profile, 1280.0f, 720.0f, 2.5f, verts, indices);
    CHECK(verts.size() == static_cast<std::size_t>(profile.sunShaftCount * 4));
    CHECK(indices.size() == static_cast<std::size_t>(profile.sunShaftCount * 6));

    verts.clear();
    indices.clear();
    BattleAtmosphere::appendWeatherParticleGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 2.5f, verts, indices);
    CHECK(verts.size() == static_cast<std::size_t>(profile.particleCount * 4));
    CHECK(indices.size() == static_cast<std::size_t>(profile.particleCount * 6));

    // World-space cavern torch pools glide continuously across camera pans with zero wrap snap.
    std::vector<SDL_Vertex> torchA;
    std::vector<int> torchIdxA;
    std::vector<SDL_Vertex> torchB;
    std::vector<int> torchIdxB;
    BattleAtmosphere::appendCavernTorchGeometry(1280.0f, 720.0f, 330.0f, 200.0f, 1.5f, torchA, torchIdxA);
    BattleAtmosphere::appendCavernTorchGeometry(1280.0f, 720.0f, 340.0f, 200.0f, 1.5f, torchB, torchIdxB);
    REQUIRE_FALSE(torchA.empty());
    REQUIRE_FALSE(torchB.empty());
    // Every visible torch center at x=330 shifts by exactly -10 px when worldOriginX moves from 330 to 340.
    int matchedTorches = 0;
    for (std::size_t i = 0; i < torchA.size(); i += 4)
    {
        const float ax = 0.5f * (torchA[i].position.x + torchA[i + 2].position.x);
        const float ay = 0.5f * (torchA[i].position.y + torchA[i + 2].position.y);
        for (std::size_t j = 0; j < torchB.size(); j += 4)
        {
            const float bx = 0.5f * (torchB[j].position.x + torchB[j + 2].position.x);
            const float by = 0.5f * (torchB[j].position.y + torchB[j + 2].position.y);
            if (std::abs((bx - ax) + 10.0f) < 0.01f && std::abs(by - ay) < 0.01f)
            {
                ++matchedTorches;
                break;
            }
        }
    }
    CHECK(matchedTorches >= 3);
}
