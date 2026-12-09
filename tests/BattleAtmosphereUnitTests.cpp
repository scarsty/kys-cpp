#include "BattleAtmosphere.h"
#include "BiomeKit.h"

#include <catch2/catch_test_macros.hpp>
#include <cmath>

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

    std::vector<BattleGroundQuad> quads;
    BattleAtmosphere::buildCastShadowQuads(shadows, profile, quads);
    REQUIRE(quads.size() == 4);

    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    BattleAtmosphere::appendClassicGroundQuads(quads, 0.0f, 0.0f, 0.0f, 0.0f, 4000.0f, 4000.0f, verts, indices);
    CHECK(verts.size() == 16);
    CHECK(indices.size() == 24);

    // Paper 2.5D projection emits geometry when in front of near plane and rejects fully behind-near quads.
    verts.clear();
    indices.clear();
    BattleAtmosphere::appendPaperGroundQuads(
        quads,
        0.75f,
        8.0f,
        1280.0f,
        720.0f,
        [](Pointf) { return 50.0f; },
        [](Pointf w) { return Pointf{ w.x * 0.2f, w.y * 0.1f, 50.0f }; },
        verts,
        indices);
    CHECK(verts.size() == 16);
    CHECK(indices.size() == 24);

    verts.clear();
    indices.clear();
    BattleAtmosphere::appendPaperGroundQuads(
        quads,
        0.75f,
        8.0f,
        1280.0f,
        720.0f,
        [](Pointf) { return 4.0f; },
        [](Pointf w) { return Pointf{ w.x * 0.2f, w.y * 0.1f, 4.0f }; },
        verts,
        indices);
    CHECK(verts.empty());
    CHECK(indices.empty());

    // Partial near-plane clipping preserves a quad straddling nearPlane and linearly interpolates its UVs.
    const std::vector<BattleGroundQuad> straddle{ {
        .wx = { 100.0f, 300.0f, 300.0f, 100.0f },
        .wy90 = { 0.0f, 0.0f, 100.0f, 100.0f },
        .u = { 0.0f, 1.0f, 1.0f, 0.0f },
        .v = { 0.0f, 0.0f, 1.0f, 1.0f },
        .color = { 1.0f, 1.0f, 1.0f, 1.0f },
    } };
    verts.clear();
    indices.clear();
    // Depth = wy90 - 42 (so wy90=0 is at depth -42 behind nearPlane=8, wy90=100 is at depth +58 in front -> cut at wy90=50, v=0.5).
    BattleAtmosphere::appendPaperGroundQuads(
        straddle,
        0.90f,
        8.0f,
        1280.0f,
        720.0f,
        [](Pointf w) { return w.y - 42.0f; },
        [](Pointf w) { return Pointf{ w.x, w.y, std::max(8.0f, w.y - 42.0f) }; },
        verts,
        indices);
    REQUIRE(verts.size() == 4);
    REQUIRE(indices.size() == 6);
    float minV = 1.0f;
    float maxV = 0.0f;
    for (const auto& v : verts)
    {
        minV = std::min(minV, v.tex_coord.y);
        maxV = std::max(maxV, v.tex_coord.y);
    }
    CHECK(std::abs(minV - 0.5f) < 0.002f);
    CHECK(std::abs(maxV - 1.0f) < 0.002f);

    // Single corner behind near plane clips into a 5-vertex pentagon (3 triangles = 9 indices).
    verts.clear();
    indices.clear();
    BattleAtmosphere::appendPaperGroundQuads(
        straddle,
        0.90f,
        8.0f,
        1280.0f,
        720.0f,
        [](Pointf w) { return (w.x - 100.0f) * 0.2f + w.y * 0.2f; },
        [](Pointf w) { return Pointf{ w.x, w.y, std::max(8.0f, (w.x - 100.0f) * 0.2f + w.y * 0.2f) }; },
        verts,
        indices);
    REQUIRE(verts.size() == 5);
    REQUIRE(indices.size() == 9);
}

TEST_CASE("BattleAtmosphere ground lighting stays clamped inside the 64x64 terrain diamond", "[chess][atmosphere]")
{
    auto assertInsideDiamond = [](const BattleGroundQuad& q) {
        for (std::size_t k = 0; k < 4; ++k)
        {
            const float dx = q.wx[k] / 36.0f - 64.0f;
            const float dy = q.wy90[k] / 36.0f;
            const float tx = 0.5f * (dx + dy);
            const float ty = 0.5f * (dy - dx);
            CHECK(tx >= -1e-3f);
            CHECK(tx <= 64.0f + 1e-3f);
            CHECK(ty >= -1e-3f);
            CHECK(ty <= 64.0f + 1e-3f);
        }
    };

    // Edge cast shadow on (63, 63) must clamp strictly within [0, 64] x [0, 64].
    const auto profile = BattleAtmosphere::profileForBattlefield(23);
    const std::vector<BattleCastShadow> edgeShadow{ { 63.85f, 63.5f, 1.5f, 1.5f, 68 } };
    std::vector<BattleGroundQuad> quads;
    BattleAtmosphere::buildCastShadowQuads(edgeShadow, profile, quads);
    REQUIRE(quads.size() == 1);
    assertInsideDiamond(quads[0]);

    // Sun shafts stay strictly inside the terrain diamond across all segments.
    BattleAtmosphere::buildSunShaftQuads(profile, 12.3, quads);
    REQUIRE(quads.size() == static_cast<std::size_t>(profile.sunShaftCount * 8));
    for (const auto& q : quads)
    {
        assertInsideDiamond(q);
    }

    // Cavern torches stay inside the terrain diamond and skip areas far from walkable cavern floor.
    ChessBattlefieldDefinition cave;
    cave.id = 16;
    cave.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
    for (int y = 26; y <= 36; ++y)
    {
        for (int x = 26; x <= 36; ++x)
        {
            cave.layers[static_cast<std::size_t>(y * BiomeKitScenePlan::kGridSize + x)] = static_cast<std::int16_t>(1859 * 2);
        }
    }
    const auto cavePlan = resolveBattlefieldBiomeKit(cave);
    REQUIRE(cavePlan.has_value());
    BattleAtmosphere::buildCavernTorchQuads(&*cavePlan, 1.5, quads);
    REQUIRE_FALSE(quads.empty());
    CHECK(quads.size() < 36);
    for (const auto& q : quads)
    {
        assertInsideDiamond(q);
    }
}

TEST_CASE("BattleAtmosphere wraps each effect continuously past 10 hours with no clock-reset jump", "[chess][atmosphere]")
{
    const auto profile = BattleAtmosphere::profileForBattlefield(23);

    // Cloud shadow phase across 36,000 s (10 h) must advance smoothly by ~2.8 px over 0.2 s, never jumping by 760 px.
    std::vector<SDL_Vertex> vA, vB;
    std::vector<int> iA, iB;
    BattleAtmosphere::appendCloudShadowGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 35999.9, vA, iA);
    BattleAtmosphere::appendCloudShadowGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 36000.1, vB, iB);
    REQUIRE_FALSE(vA.empty());
    REQUIRE_FALSE(vB.empty());
    const float cloudDeltaX = vB[0].position.x - vA[0].position.x;
    const float wrappedCloudDelta = std::fmod(cloudDeltaX + 920.0f + 460.0f, 920.0f) - 460.0f;
    CHECK(std::abs(wrappedCloudDelta - (profile.cloudScrollX * 0.2f)) < 0.05f);

    // Weather particles must also move smoothly across 36,000 s without resetting.
    vA.clear();
    iA.clear();
    vB.clear();
    iB.clear();
    BattleAtmosphere::appendWeatherParticleGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 35999.9, vA, iA);
    BattleAtmosphere::appendWeatherParticleGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 36000.1, vB, iB);
    REQUIRE(vA.size() == static_cast<std::size_t>(profile.particleCount * 4));
    REQUIRE(vB.size() == vA.size());
    for (std::size_t p = 0; p < vA.size(); p += 4)
    {
        const float ax = 0.5f * (vA[p].position.x + vA[p + 2].position.x);
        const float bx = 0.5f * (vB[p].position.x + vB[p + 2].position.x);
        const float spanW = 1280.0f + 56.0f;
        const float dx = std::fmod((bx - ax) + spanW + spanW * 0.5f, spanW) - spanW * 0.5f;
        CHECK(std::abs(dx) < 20.0f);
    }

    // Procedural textures remain compact and valid.
    const auto shadowRgba = BattleAtmosphere::generateSoftShadowRgba();
    CHECK(shadowRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kShadowTextureSize * BattleAtmosphere::kShadowTextureSize * 4));
    const int mid = (BattleAtmosphere::kShadowTextureSize / 2) * BattleAtmosphere::kShadowTextureSize + (BattleAtmosphere::kShadowTextureSize / 2);
    CHECK(shadowRgba[static_cast<std::size_t>(mid * 4 + 3)] > 240);
    CHECK(shadowRgba[3] == 0);
    CHECK(BattleAtmosphere::generateCloudShadowRgba(profile).size()
        == static_cast<std::size_t>(BattleAtmosphere::kCloudTextureSize * BattleAtmosphere::kCloudTextureSize * 4));
    CHECK(BattleAtmosphere::generateSunShaftRgba().size()
        == static_cast<std::size_t>(BattleAtmosphere::kSunShaftTextureW * BattleAtmosphere::kSunShaftTextureH * 4));
    CHECK(BattleAtmosphere::generateWeatherAtlasRgba().size()
        == static_cast<std::size_t>(BattleAtmosphere::kWeatherAtlasW * BattleAtmosphere::kWeatherAtlasH * 4));
}
