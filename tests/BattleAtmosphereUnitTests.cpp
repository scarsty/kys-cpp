#include "BattleAtmosphere.h"
#include "BattleSceneRenderMath.h"
#include "BiomeKit.h"
#include "Camera.h"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <memory>
#include <numbers>
#include <string_view>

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
    CHECK(shaolin.weather == BattleWeatherKind::TempleIncense);
    CHECK(shaolin.enableCloudShadows);
    CHECK(shaolin.sunShaftCount == 3);

    const auto kongtong = BattleAtmosphere::profileForBattlefield(5);
    CHECK(kongtong.preset == BattleAtmospherePreset::MistyMountainRain);
    CHECK(kongtong.weather == BattleWeatherKind::MountainMistRain);
    CHECK(kongtong.particleCount == 44);
    CHECK(kongtong.enableCloudShadows);

    const auto taishan = BattleAtmosphere::profileForBattlefield(10);
    CHECK(taishan.preset == BattleAtmospherePreset::SunsetRidge);
    CHECK(taishan.weather == BattleWeatherKind::ForestLeaves);
    CHECK(taishan.sunShaftCount == 4);

    const auto leigu = BattleAtmosphere::profileForSubMap(53);
    CHECK(leigu.preset == BattleAtmospherePreset::BambooHermitage);
    CHECK(leigu.weather == BattleWeatherKind::ForestLeaves);
    CHECK(leigu.enableCloudShadows);
    CHECK(leigu.aerialRayCount == 4);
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

    // Solid 2x2 Shaolin wall block: under the upright oblique sun vector (+0.62, -1.24),
    // (20,21) has walls on E (21,21), N (20,20), and NE (21,20), so (20,21) suppresses its shadow,
    // while the 4 exposed Classic faces ((20,20) N, (21,21) E, (21,20) E+N) each emit 1 perpendicular
    // under-wall tuck quad + 1 oblique directional cast strip = 8 WallStrips.
    // Plus 1 tree at (24,24) and 1 prop (bronze cauldron 1487) at (26,26) -> 2 RadialEllipse shadows = 10 total.
    setBldg(20, 20, 2186);
    setBldg(21, 20, 2186);
    setBldg(20, 21, 2186);
    setBldg(21, 21, 2186);
    setBldg(24, 24, 1400);
    setBldg(26, 26, 1487);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());
    const auto profile = BattleAtmosphere::profileForBattlefield(8);

    std::vector<BattleCastShadow> shadows;
    BattleAtmosphere::buildCastShadows(*plan, profile, Point{ 22, 22 }, 10, 10, shadows);
    REQUIRE(shadows.size() == 10);
    int castStripCount = 0;
    int tuckStripCount = 0;
    int radialCount = 0;
    for (const auto& s : shadows)
    {
        if (s.shape == BattleShadowShape::WallStrip)
        {
            if (s.uniformBaseAlpha) ++tuckStripCount;
            else ++castStripCount;
        }
        else
        {
            ++radialCount;
        }
    }
    CHECK(castStripCount == 4);
    CHECK(tuckStripCount == 4);
    CHECK(radialCount == 2);

    std::vector<BattleGroundQuad> quads;
    BattleAtmosphere::buildCastShadowQuads(shadows, profile, quads);
    REQUIRE(quads.size() == 10);

    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    BattleAtmosphere::appendClassicGroundQuads(quads, 0.0f, 0.0f, 0.0f, 0.0f, 4000.0f, 4000.0f, verts, indices);
    CHECK(verts.size() == 40);
    CHECK(indices.size() == 60);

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
        indices,
        1);
    CHECK(verts.size() == 40);
    CHECK(indices.size() == 60);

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
        indices,
        1);
    CHECK(verts.empty());
    CHECK(indices.empty());

    // Paper 2.5D fence/balustrade shadows extrude from the exact Paper wall mesh outer edges [x, x+1] x [y, y+1]
    // so they are never hidden beneath the extruded wall footprint; cave cliffs align to [x-0.5, x+0.5] x [y-0.5, y+0.5].
    {
        ChessBattlefieldDefinition fenceBf;
        fenceBf.id = 4;
        fenceBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
        for (int y = 20; y <= 22; ++y)
        {
            fenceBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + 20)] =
                static_cast<std::int16_t>(1429 * 2);
        }
        const auto fencePlan = resolveBattlefieldBiomeKit(fenceBf);
        REQUIRE(fencePlan.has_value());
        std::vector<BattleCastShadow> paperShadows;
        BattleAtmosphere::buildCastShadows(
            *fencePlan, BattleAtmosphere::profileForBattlefield(4), Point{ 20, 21 }, 6, 6,
            paperShadows, {}, 0, BattleShadowLayout::Paper25D);
        // Middle fence cell (20,21) exposes east face at x=21.0 spanning y=[21,22] and casts strictly past x=21.0.
        bool foundMiddleEast = false;
        for (const auto& s : paperShadows)
        {
            if (s.shape == BattleShadowShape::WallStrip && std::abs(s.edgeX0 - 21.0f) < 1e-4f
                && std::abs(s.edgeY0 - 21.0f) < 1e-4f && std::abs(s.edgeY1 - 22.0f) < 1e-4f)
            {
                CHECK(s.edgeX0 + s.castDx > 21.25f);
                CHECK(s.castDy < -0.5f);
                foundMiddleEast = true;
            }
        }
        CHECK(foundMiddleEast);

        // Exposed outer balustrade corner (20,20) exposes both east and north faces with one shared sun vector
        // so both strips meet at the exact same outer NE corner vertex (21 + dx, 20 + dy) with zero wedge gap.
        const BattleCastShadow* cornerEast = nullptr;
        const BattleCastShadow* cornerNorth = nullptr;
        for (const auto& s : paperShadows)
        {
            if (s.shape != BattleShadowShape::WallStrip) continue;
            if (std::abs(s.edgeX0 - 21.0f) < 1e-4f && std::abs(s.edgeY0 - 20.0f) < 1e-4f && std::abs(s.edgeY1 - 21.0f) < 1e-4f)
            {
                cornerEast = &s;
            }
            if (std::abs(s.edgeY0 - 20.0f) < 1e-4f && std::abs(s.edgeX0 - 20.0f) < 1e-4f && std::abs(s.edgeX1 - 21.0f) < 1e-4f)
            {
                cornerNorth = &s;
            }
        }
        REQUIRE(cornerEast != nullptr);
        REQUIRE(cornerNorth != nullptr);
        CHECK(std::abs((cornerEast->edgeX0 + cornerEast->castDx) - (cornerNorth->edgeX1 + cornerNorth->castDx)) < 1e-4f);
        CHECK(std::abs((cornerEast->edgeY0 + cornerEast->castDy) - (cornerNorth->edgeY1 + cornerNorth->castDy)) < 1e-4f);

        ChessBattlefieldDefinition caveBf;
        caveBf.id = 16;
        caveBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
        for (int y = 18; y <= 22; ++y)
        {
            for (int x = 18; x <= 22; ++x)
            {
                caveBf.layers[static_cast<std::size_t>(y * BiomeKitScenePlan::kGridSize + x)] = static_cast<std::int16_t>(1859 * 2);
            }
        }
        caveBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + 20 * BiomeKitScenePlan::kGridSize + 20)] =
            static_cast<std::int16_t>(1941 * 2);
        const auto cavePlan = resolveBattlefieldBiomeKit(caveBf);
        REQUIRE(cavePlan.has_value());
        BattleAtmosphere::buildCastShadows(
            *cavePlan, BattleAtmosphere::profileForBattlefield(16), Point{ 20, 20 }, 4, 4,
            paperShadows, {}, 0, BattleShadowLayout::Paper25D);
        bool foundCaveHalfCell = false;
        for (const auto& s : paperShadows)
        {
            if (s.shape == BattleShadowShape::WallStrip && std::abs(s.edgeX0 - 20.5f) < 1e-4f
                && std::abs(s.edgeY0 - 19.5f) < 1e-4f && std::abs(s.edgeY1 - 20.5f) < 1e-4f)
            {
                CHECK(s.edgeX0 + s.castDx > 21.0f);
                foundCaveHalfCell = true;
            }
        }
        CHECK(foundCaveHalfCell);
    }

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
        indices,
        1);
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
        indices,
        1);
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

    // Edge cast shadow on (63, 63) must clamp strictly within [0, 64] x [0, 64] for both RadialEllipse and WallStrip.
    const auto profile = BattleAtmosphere::profileForBattlefield(23);
    const std::vector<BattleCastShadow> edgeShadows{
        { .shape = BattleShadowShape::RadialEllipse, .gridX = 63.85f, .gridY = 63.5f, .halfGridX = 1.5f, .halfGridY = 1.5f, .alpha = 68 },
        { .shape = BattleShadowShape::WallStrip, .edgeX0 = 63.1f, .edgeY0 = 62.5f, .edgeX1 = 63.1f, .edgeY1 = 63.5f, .castDx = 1.75f, .castDy = 0.36f, .alpha = 140 },
    };
    std::vector<BattleGroundQuad> quads;
    BattleAtmosphere::buildCastShadowQuads(edgeShadows, profile, quads);
    REQUIRE(quads.size() == 2);
    assertInsideDiamond(quads[0]);
    assertInsideDiamond(quads[1]);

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

    // Aerial volumetric sunbeams must move smoothly across 36,000 s AND wrap strictly offscreen with zero pop-in.
    vA.clear();
    iA.clear();
    vB.clear();
    iB.clear();
    BattleAtmosphere::appendAerialSunRayGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 35999.9, vA, iA);
    BattleAtmosphere::appendAerialSunRayGeometry(profile, 1280.0f, 720.0f, 100.0f, 50.0f, 36000.1, vB, iB);
    REQUIRE(vA.size() == static_cast<std::size_t>(profile.aerialRayCount * 4));
    REQUIRE(vB.size() == vA.size());
    for (std::size_t r = 0; r < vA.size(); r += 4)
    {
        const float dx = vB[r].position.x - vA[r].position.x;
        if (std::abs(dx) > 50.0f)
        {
            // Across a wrap transition, both pre-wrap (offscreen right) and post-wrap (offscreen left) quads stay invisible.
            float minPrev = 1e9f;
            float maxNext = -1e9f;
            for (std::size_t k = 0; k < 4; ++k)
            {
                minPrev = std::min(minPrev, vA[r + k].position.x);
                maxNext = std::max(maxNext, vB[r + k].position.x);
            }
            CHECK(minPrev >= 1280.0f);
            CHECK(maxNext <= 0.0f);
        }
        else
        {
            CHECK(std::abs(dx) < 12.0f);
        }
    }
    // Step explicitly across a full wrap cycle on 1280x720 and confirm every observed wrap jump happens strictly offscreen.
    bool sawOffscreenWrap = false;
    std::vector<SDL_Vertex> prevRays;
    std::vector<int> rayIdx;
    BattleAtmosphere::appendAerialSunRayGeometry(profile, 1280.0f, 720.0f, 0.0f, 0.0f, 0.0, prevRays, rayIdx);
    for (int step = 1; step <= 260; ++step)
    {
        std::vector<SDL_Vertex> curRays;
        rayIdx.clear();
        BattleAtmosphere::appendAerialSunRayGeometry(profile, 1280.0f, 720.0f, 0.0f, 0.0f, static_cast<double>(step), curRays, rayIdx);
        REQUIRE(curRays.size() == prevRays.size());
        for (std::size_t r = 0; r < curRays.size(); r += 4)
        {
            if (curRays[r].position.x < prevRays[r].position.x - 500.0f)
            {
                sawOffscreenWrap = true;
                float minPrev = 1e9f;
                float maxCur = -1e9f;
                for (std::size_t k = 0; k < 4; ++k)
                {
                    minPrev = std::min(minPrev, prevRays[r + k].position.x);
                    maxCur = std::max(maxCur, curRays[r + k].position.x);
                }
                CHECK(minPrev >= 1280.0f);
                CHECK(maxCur <= 0.0f);
            }
        }
        prevRays = std::move(curRays);
    }
    CHECK(sawOffscreenWrap);

    // Dynamic weather state: exact analytical windDisplacement derivative matches windGust, clouds couple to sunlight,
    // and MountainMistRain modulates rain streaks smoothly.
    const double t0 = 36000.0;
    const double dt = 0.005;
    const auto dMinus = BattleAtmosphere::evaluateDynamicState(profile, t0 - dt);
    const auto dMid = BattleAtmosphere::evaluateDynamicState(profile, t0);
    const auto dPlus = BattleAtmosphere::evaluateDynamicState(profile, t0 + dt);
    const float numericalSpeed = 1.26f + (dPlus.windDisplacement - dMinus.windDisplacement) / static_cast<float>(2.0 * dt);
    CHECK(std::abs(numericalSpeed - dMid.windGust) < 0.005f);
    CHECK(dMid.sunlightFactor >= 0.45f);
    CHECK(dMid.sunlightFactor <= 1.22f);

    const auto rainProfile = BattleAtmosphere::profileForBattlefield(5);
    bool sawRain = false;
    bool sawMistOnly = false;
    for (int step = 0; step < 80; ++step)
    {
        const double ts = static_cast<double>(step) * 1.5;
        const auto rd = BattleAtmosphere::evaluateDynamicState(rainProfile, ts);
        if (rd.rainIntensity > 0.35f) sawRain = true;
        if (rd.rainIntensity < 0.03f) sawMistOnly = true;
    }
    CHECK(sawRain);
    CHECK(sawMistOnly);

    // Procedural textures remain compact and valid (128x64 dual shadow atlas: radial left + wall-strip right).
    const auto shadowRgba = BattleAtmosphere::generateSoftShadowRgba();
    CHECK(shadowRgba.size() == static_cast<std::size_t>(BattleAtmosphere::kShadowTextureW * BattleAtmosphere::kShadowTextureH * 4));
    const int radialMid = (BattleAtmosphere::kShadowTextureH / 2) * BattleAtmosphere::kShadowTextureW + 31;
    const int gutterPx = (BattleAtmosphere::kShadowTextureH / 2) * BattleAtmosphere::kShadowTextureW + 64;
    const int stripBase = (BattleAtmosphere::kShadowTextureH / 2) * BattleAtmosphere::kShadowTextureW + 67;
    const int stripTip = (BattleAtmosphere::kShadowTextureH / 2) * BattleAtmosphere::kShadowTextureW + 127;
    CHECK(shadowRgba[static_cast<std::size_t>(radialMid * 4 + 3)] > 240);
    CHECK(shadowRgba[3] == 0);
    CHECK(shadowRgba[static_cast<std::size_t>(gutterPx * 4 + 3)] == 0);
    CHECK(shadowRgba[static_cast<std::size_t>(stripBase * 4 + 3)] > 240);
    CHECK(shadowRgba[static_cast<std::size_t>(stripTip * 4 + 3)] == 0);
    CHECK(BattleAtmosphere::generateCloudShadowRgba(profile).size()
        == static_cast<std::size_t>(BattleAtmosphere::kCloudTextureSize * BattleAtmosphere::kCloudTextureSize * 4));
    CHECK(BattleAtmosphere::generateSunShaftRgba().size()
        == static_cast<std::size_t>(BattleAtmosphere::kSunShaftTextureW * BattleAtmosphere::kSunShaftTextureH * 4));
    CHECK(BattleAtmosphere::generateWeatherAtlasRgba().size()
        == static_cast<std::size_t>(BattleAtmosphere::kWeatherAtlasW * BattleAtmosphere::kWeatherAtlasH * 4));
}

TEST_CASE("BattleAtmosphere subdivides Paper perspective quads and clips near-plane cliff faces accurately",
    "[chess][atmosphere]")
{
    auto gridToPaperWorld = [](float gx, float gy, float gz) -> Pointf {
        return { (-gy + gx + 64.0f) * 36.0f, (gy + gx) * 36.0f, gz };
    };

    // 1. Steep Paper perspective camera (distance 220, height 80) over a Field 16 cavern torch pool near (28.03, 36.64).
    // With 3D world-space subdivision, the projected screen point of the torch's world center must sample UV ~= (0.5, 0.5).
    {
        const float cx = 28.03f;
        const float cy = 36.64f;
        const float rx = 4.2f;
        const float ry = 4.2f;
        const Pointf p0 = gridToPaperWorld(cx - rx, cy - ry, 0.90f);
        const Pointf p1 = gridToPaperWorld(cx + rx, cy - ry, 0.90f);
        const Pointf p2 = gridToPaperWorld(cx + rx, cy + ry, 0.90f);
        const Pointf p3 = gridToPaperWorld(cx - rx, cy + ry, 0.90f);
        const std::vector<BattleGroundQuad> torchQuads{ {
            .wx = { p0.x, p1.x, p2.x, p3.x },
            .wy90 = { p0.y, p1.y, p2.y, p3.y },
            .u = { 0.0f, 1.0f, 1.0f, 0.0f },
            .v = { 0.0f, 0.0f, 1.0f, 1.0f },
            .color = { 1.0f, 0.72f, 0.42f, 0.45f },
        } };

        const Pointf worldCenter = gridToPaperWorld(cx, cy, 0.90f);
        // Position camera 220 units away at height 80 so the near corners cross close to / behind the near plane.
        const float camAngle = std::numbers::pi_v<float> * 0.5f;
        const Pointf camCenter = gridToPaperWorld(cx, cy - 1.5f, 0.0f);
        const Pointf camPos{
            camCenter.x + std::cos(camAngle) * 220.0f,
            camCenter.y + std::sin(camAngle) * 220.0f,
            80.0f,
        };
        const Camera camera(camPos, camCenter, 1280.0f, 720.0f, 60.0f, 8.0f);
        const Pointf projectedCenter = camera.project(worldCenter);
        REQUIRE(camera.getDepth(worldCenter) > camera.getNearPlane());

        std::vector<SDL_Vertex> verts;
        std::vector<int> indices;
        BattleAtmosphere::appendPaperGroundQuads(
            torchQuads,
            0.90f,
            camera.getNearPlane(),
            camera.viewportWidth(),
            camera.viewportHeight(),
            [&](Pointf p) { return camera.getDepth(p); },
            [&](Pointf p) { return camera.project(p); },
            verts,
            indices,
            6);
        REQUIRE_FALSE(indices.empty());

        // Evaluate the screen-space affine UV that SDL samples at projectedCenter inside the emitted triangles.
        bool foundTriangle = false;
        float sampledU = -1.0f;
        float sampledV = -1.0f;
        for (std::size_t t = 0; t + 2 < indices.size(); t += 3)
        {
            const auto& a = verts[static_cast<std::size_t>(indices[t])];
            const auto& b = verts[static_cast<std::size_t>(indices[t + 1])];
            const auto& c = verts[static_cast<std::size_t>(indices[t + 2])];
            const float denom = (b.position.y - c.position.y) * (a.position.x - c.position.x)
                + (c.position.x - b.position.x) * (a.position.y - c.position.y);
            if (std::abs(denom) < 1e-5f)
            {
                continue;
            }
            const float w0 = ((b.position.y - c.position.y) * (projectedCenter.x - c.position.x)
                + (c.position.x - b.position.x) * (projectedCenter.y - c.position.y)) / denom;
            const float w1 = ((c.position.y - a.position.y) * (projectedCenter.x - c.position.x)
                + (a.position.x - c.position.x) * (projectedCenter.y - c.position.y)) / denom;
            const float w2 = 1.0f - w0 - w1;
            if (w0 >= -1e-4f && w1 >= -1e-4f && w2 >= -1e-4f)
            {
                sampledU = w0 * a.tex_coord.x + w1 * b.tex_coord.x + w2 * c.tex_coord.x;
                sampledV = w0 * a.tex_coord.y + w1 * b.tex_coord.y + w2 * c.tex_coord.y;
                foundTriangle = true;
                break;
            }
        }
        REQUIRE(foundTriangle);
        CHECK(std::abs(sampledU - 0.5f) < 0.01f);
        CHECK(std::abs(sampledV - 0.5f) < 0.01f);
    }

    // 2. Field 16 cliff face at (22, 17) straddling nearPlane=8 under camera centered at (18, 18), dist 220, height 80, angle 45 deg.
    // The shared clipQuadToNearPlane helper preserves the visible portion (5 vertices) with exact interpolated UVs.
    {
        const Pointf camCenter = gridToPaperWorld(18.0f, 18.0f, 0.0f);
        const float angle = std::numbers::pi_v<float> * 0.25f;
        const Pointf camPos{
            camCenter.x + std::cos(angle) * 220.0f,
            camCenter.y + std::sin(angle) * 220.0f,
            80.0f,
        };
        const Camera camera(camPos, camCenter, 1280.0f, 720.0f, 60.0f, 8.0f);
        const auto corners = BattleSceneRenderMath::paperCaveCellCorners(22, 17, 64, 36.0f);
        // South/east cliff face extruding from z=0 to z=84 along corners[2]..corners[3].
        const std::array<Pointf, 4> cliffFace{
            Pointf{ corners[3].x, corners[3].y, 84.0f },
            Pointf{ corners[2].x, corners[2].y, 84.0f },
            Pointf{ corners[2].x, corners[2].y, 0.0f },
            Pointf{ corners[3].x, corners[3].y, 0.0f },
        };
        const std::array<PaperClipVertex, 4> input{
            PaperClipVertex{ cliffFace[0], 0.0f, 0.0f, camera.getDepth(cliffFace[0]) },
            PaperClipVertex{ cliffFace[1], 16.0f, 0.0f, camera.getDepth(cliffFace[1]) },
            PaperClipVertex{ cliffFace[2], 16.0f, 16.0f, camera.getDepth(cliffFace[2]) },
            PaperClipVertex{ cliffFace[3], 0.0f, 16.0f, camera.getDepth(cliffFace[3]) },
        };
        const float clipDepth = camera.getNearPlane() + 1e-3f;
        int behindIdx = -1;
        int behindCount = 0;
        for (int k = 0; k < 4; ++k)
        {
            if (input[static_cast<std::size_t>(k)].depth < clipDepth)
            {
                behindIdx = k;
                ++behindCount;
            }
        }
        REQUIRE(behindCount == 1);
        REQUIRE(behindIdx >= 0);

        std::array<PaperClipVertex, 6> clipped{};
        const std::size_t outCount = clipQuadToNearPlane(input, clipDepth, clipped);
        REQUIRE(outCount == 5);

        // Verify both near-plane intersection vertices carry the exact linearly interpolated UVs along their clipped edges.
        const auto& prevV = input[static_cast<std::size_t>((behindIdx + 3) % 4)];
        const auto& currV = input[static_cast<std::size_t>(behindIdx)];
        const auto& nextV = input[static_cast<std::size_t>((behindIdx + 1) % 4)];
        const float tEnter = (clipDepth - prevV.depth) / (currV.depth - prevV.depth);
        const float tExit = (clipDepth - currV.depth) / (nextV.depth - currV.depth);
        const float enterU = prevV.u + (currV.u - prevV.u) * tEnter;
        const float enterV = prevV.v + (currV.v - prevV.v) * tEnter;
        const float exitU = currV.u + (nextV.u - currV.u) * tExit;
        const float exitV = currV.v + (nextV.v - currV.v) * tExit;

        bool matchedEnter = false;
        bool matchedExit = false;
        for (std::size_t k = 0; k < outCount; ++k)
        {
            CHECK(clipped[k].depth >= clipDepth - 1e-4f);
            if (std::abs(clipped[k].depth - clipDepth) < 1e-3f)
            {
                if (std::abs(clipped[k].u - enterU) < 1e-3f && std::abs(clipped[k].v - enterV) < 1e-3f)
                {
                    matchedEnter = true;
                }
                if (std::abs(clipped[k].u - exitU) < 1e-3f && std::abs(clipped[k].v - exitV) < 1e-3f)
                {
                    matchedExit = true;
                }
            }
        }
        CHECK(matchedEnter);
        CHECK(matchedExit);
    }

    // 3. Partially visible Paper unit straddling the near plane still produces a valid clamped hit target for inspection.
    {
        const Pointf camCenter = gridToPaperWorld(20.0f, 20.0f, 0.0f);
        const float camAngle = std::numbers::pi_v<float> * 0.5f;
        const Pointf camPos{
            camCenter.x + std::cos(camAngle) * 220.0f,
            camCenter.y + std::sin(camAngle) * 220.0f,
            80.0f,
        };
        const Camera camera(camPos, camCenter, 1280.0f, 720.0f, 60.0f, 8.0f);
        const Pointf viewDir{ -std::cos(camAngle), -std::sin(camAngle), 0.0f };
        const Pointf paperRight{ viewDir.y, -viewDir.x, 0.0f };
        // Place the unit 14 world units ahead of the camera along the horizontal view direction (feet on z=0).
        const Pointf unitAnchor{ camPos.x + viewDir.x * 14.0f, camPos.y + viewDir.y * 14.0f, 0.0f };
        const std::array<Pointf, 4> bodyCorners{
            unitAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            unitAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            unitAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
            unitAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
        };
        // Upper corners sit behind nearPlane=8 while the lower body sits in front and projects inside the viewport.
        REQUIRE(camera.getDepth(bodyCorners[0]) < camera.getNearPlane());
        REQUIRE(camera.getDepth(bodyCorners[1]) < camera.getNearPlane());
        REQUIRE(camera.getDepth(bodyCorners[2]) > camera.getNearPlane());
        REQUIRE(camera.getDepth(bodyCorners[3]) > camera.getNearPlane());

        int projectedVertexCount = 0;
        const auto bounds = projectClippedPaperQuadBounds(
            bodyCorners,
            camera.getNearPlane(),
            camera.viewportWidth(),
            camera.viewportHeight(),
            [&](Pointf p) { return camera.getDepth(p); },
            [&](Pointf p) {
                ++projectedVertexCount;
                CHECK(camera.getDepth(p) >= camera.getNearPlane());
                return camera.project(p);
            });
        REQUIRE(bounds.has_value());
        REQUIRE(projectedVertexCount >= 3);
        CHECK(bounds->minX >= 0.0f);
        CHECK(bounds->maxX <= 1280.0f);
        CHECK(bounds->minY >= 0.0f);
        CHECK(bounds->maxY <= 720.0f);
        CHECK(bounds->maxX > bounds->minX);
        CHECK(bounds->maxY > bounds->minY);
        const Pointf visibleTorso = camera.project(unitAnchor + Pointf{ 0.0f, 0.0f, 75.0f });
        REQUIRE(visibleTorso.y >= 0.0f);
        REQUIRE(visibleTorso.y <= 720.0f);
        CHECK(visibleTorso.x >= bounds->minX);
        CHECK(visibleTorso.x <= bounds->maxX);
        CHECK(visibleTorso.y >= bounds->minY);
        CHECK(visibleTorso.y <= bounds->maxY);

        // At 8 world units ahead of the camera, clipping also moves the top screen bound visibly down from y=0.
        const Pointf closeAnchor{ camPos.x + viewDir.x * 8.0f, camPos.y + viewDir.y * 8.0f, 0.0f };
        const std::array<Pointf, 4> closeCorners{
            closeAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            closeAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            closeAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
            closeAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
        };
        const auto closeBounds = projectClippedPaperQuadBounds(
            closeCorners,
            camera.getNearPlane(),
            camera.viewportWidth(),
            camera.viewportHeight(),
            [&](Pointf p) { return camera.getDepth(p); },
            [&](Pointf p) {
                CHECK(camera.getDepth(p) >= camera.getNearPlane());
                return camera.project(p);
            });
        REQUIRE(closeBounds.has_value());
        CHECK(closeBounds->minY > 150.0f);

        // 4. Paper actor additive lighting mesh (diffuse + scatter) clips against the same near plane as the base sprite,
        // so rows behind the near plane (e.g. z=82 at 8 units ahead) never leak glow above the clipped sprite top (~y=250).
        const float clipDepth = camera.getNearPlane() + 1e-3f;
        const std::array<float, 3> rowZ{ 120.0f, 82.0f, 0.0f };
        std::vector<Pointf> litWorld;
        std::vector<float> litDepths;
        std::vector<SDL_FPoint> litSource;
        std::vector<SDL_Color> litDiffuse;
        std::vector<SDL_Color> litScatter;
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float lx = (c == 0) ? -36.0f : 36.0f;
                const Pointf wp = closeAnchor + paperRight * lx + Pointf{ 0.0f, 0.0f, rowZ[static_cast<std::size_t>(r)] };
                litWorld.push_back(wp);
                litDepths.push_back(camera.getDepth(wp));
                litSource.push_back({ c == 0 ? 0.0f : 72.0f, static_cast<float>(r) * 60.0f });
                const std::uint8_t diffVal = static_cast<std::uint8_t>(200 - r * 50);
                const std::uint8_t scatVal = static_cast<std::uint8_t>(120 - r * 30);
                litDiffuse.push_back({ diffVal, 100, 40, 255 });
                litScatter.push_back({ scatVal, 60, 20, 255 });
            }
        }
        // Row 0 (z=120) and Row 1 (z=82) are behind nearPlane=8; Row 2 (z=0) is in front.
        REQUIRE(litDepths[0] < clipDepth);
        REQUIRE(litDepths[2] < clipDepth);
        REQUIRE(litDepths[4] > clipDepth);
        const std::vector<int> litIndices{
            0, 1, 2,  1, 3, 2,
            2, 3, 4,  3, 5, 4,
        };

        std::vector<SDL_FPoint> clippedDest;
        std::vector<SDL_FPoint> clippedSrc;
        std::vector<SDL_Color> clippedDiff;
        std::vector<SDL_Color> clippedScat;
        std::vector<int> clippedIdx;
        int projectedLitCount = 0;
        clipLitMeshToNearPlane(
            litWorld, litDepths, litSource, litDiffuse, litScatter, litIndices,
            clipDepth,
            [&](Pointf p) -> SDL_FPoint {
                ++projectedLitCount;
                CHECK(camera.getDepth(p) >= clipDepth - 1e-4f);
                const auto s = camera.project(p);
                return { s.x, s.y };
            },
            clippedDest, clippedSrc, clippedDiff, clippedScat, clippedIdx);
        REQUIRE(projectedLitCount >= 3);
        REQUIRE_FALSE(clippedIdx.empty());
        float minLitY = 1e9f;
        for (const auto& pt : clippedDest)
        {
            minLitY = std::min(minLitY, pt.y);
        }
        // Surviving lit mesh must match the exact near-plane cut line of the base sprite (~y=250), never leaking up to y=0.
        CHECK(minLitY > 150.0f);
        CHECK(std::abs(minLitY - closeBounds->minY) < 1.0f);

        // Verify linearly interpolated UV, diffuse, and scatter at the clipped edge between z=82 (idx 2) and z=0 (idx 4).
        const float expectedFrac = (clipDepth - litDepths[2]) / (litDepths[4] - litDepths[2]);
        const float expectedCutV = 60.0f + (120.0f - 60.0f) * expectedFrac;
        const std::uint8_t expectedDiffR = static_cast<std::uint8_t>(std::lround(150.0f + (100.0f - 150.0f) * expectedFrac));
        const std::uint8_t expectedScatR = static_cast<std::uint8_t>(std::lround(90.0f + (60.0f - 90.0f) * expectedFrac));
        bool matchedCutVertex = false;
        for (std::size_t i = 0; i < clippedSrc.size(); ++i)
        {
            if (std::abs(clippedSrc[i].y - expectedCutV) < 1e-2f
                && std::abs(static_cast<int>(clippedDiff[i].r) - static_cast<int>(expectedDiffR)) <= 1
                && std::abs(static_cast<int>(clippedScat[i].r) - static_cast<int>(expectedScatR)) <= 1)
            {
                matchedCutVertex = true;
                break;
            }
        }
        CHECK(matchedCutVertex);

        // A unit completely behind the near plane produces no hit target.
        const Pointf behindAnchor{ camPos.x - viewDir.x * 40.0f, camPos.y - viewDir.y * 40.0f, 0.0f };
        const std::array<Pointf, 4> behindCorners{
            behindAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            behindAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, 128.0f },
            behindAnchor + paperRight * 36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
            behindAnchor + paperRight * -36.0f + Pointf{ 0.0f, 0.0f, -8.0f },
        };
        CHECK_FALSE(projectClippedPaperQuadBounds(
            behindCorners,
            camera.getNearPlane(),
            camera.viewportWidth(),
            camera.viewportHeight(),
            [&](Pointf p) { return camera.getDepth(p); },
            [&](Pointf p) { return camera.project(p); }).has_value());
    }
}

TEST_CASE("BattleAtmosphere non-stacking silhouette shadows, dynamic shadow tint, and wall-to-wall blocking",
    "[chess][atmosphere]")
{
    // 1. Dynamic shadow tint stays cool slate-indigo (b > r), softens under clouds, and keeps floor grain readable.
    const auto sunnyProfile = BattleAtmosphere::profileForSubMap(53);
    const auto clearTint = BattleAtmosphere::computeDynamicShadowTint(sunnyProfile, 1.0f);
    const auto overcastTint = BattleAtmosphere::computeDynamicShadowTint(sunnyProfile, 0.55f);
    CHECK(clearTint.a == 255);
    CHECK(clearTint.b > clearTint.r);
    CHECK(clearTint.r >= 115);
    CHECK(overcastTint.r > clearTint.r);
    CHECK(overcastTint.b > clearTint.b);

    // 2. Silhouette caster classification includes all 7 bamboo variants, waving banners, cauldrons, dummy, and furniture;
    // excludes walls, fences, and flat ground clutter.
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::SharedNature, NatureKitSprite::kTreeBamboo }));
    for (int id = NatureKitSprite::kTreeBambooArch; id <= NatureKitSprite::kTreeBambooBushFlip; ++id)
    {
        CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::SharedNature, id }));
    }
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kWarBanner }));
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kWarBannerFlip }));
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kTrainingDummy }));
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kBronzeCauldron }));
    CHECK(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kStoneGoTable }));
    CHECK_FALSE(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kBambooWallBase + 5 }));
    CHECK_FALSE(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::SharedNature, NatureKitSprite::kGroundGrassBase }));
    CHECK_FALSE(BattleAtmosphere::castsSilhouetteShadow({ BiomeKitPack::MountainSect, SectKitSprite::kMeditationCushion }));

    // 3. Classic silhouette projection anchors feet at footY and shears head upright-right (above footY) with atlas UVs.
    {
        int dummyTexToken = 1;
        BattleSilhouetteCaster caster{};
        caster.texture = reinterpret_cast<SDL_Texture*>(&dummyTexToken);
        caster.srcRect = SDL_Rect{ 64, 128, 128, 256 };
        caster.footX = 400.0f;
        caster.footY = 300.0f;
        caster.dx = 32.0f;
        caster.dy = 128.0f;
        caster.scaledW = 64.0f;
        caster.scaledH = 128.0f;
        caster.opacity = 0.8f;

        std::vector<SDL_Vertex> verts;
        std::vector<int> indices;
        BattleAtmosphere::appendClassicSilhouetteQuad(caster, 512.0f, 512.0f, 1280.0f, 720.0f, verts, indices);
        REQUIRE(verts.size() == 4);
        REQUIRE(indices.size() == 6);
        // Bottom-left / bottom-right (y == footY, h == 0) stay locked directly on footY with zero detachment.
        CHECK(std::abs(verts[3].position.x - 368.0f) < 1e-3f);
        CHECK(std::abs(verts[3].position.y - 300.0f) < 1e-3f);
        CHECK(std::abs(verts[2].position.x - 432.0f) < 1e-3f);
        CHECK(std::abs(verts[2].position.y - 300.0f) < 1e-3f);
        // Top-left (h == 128) projects upright-right (+skewX * 128, +flattenY * 128 < footY).
        CHECK(std::abs(verts[0].position.x - (368.0f + 128.0f * BattleAtmosphere::kClassicSilhouetteSkewX)) < 1e-3f);
        CHECK(std::abs(verts[0].position.y - (300.0f + 128.0f * BattleAtmosphere::kClassicSilhouetteFlattenY)) < 1e-3f);
        CHECK(verts[0].position.y < caster.footY);
        // Atlas UVs are normalized by texture dimensions and carry pure black coverage alpha.
        CHECK(std::abs(verts[0].tex_coord.x - 64.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[0].tex_coord.y - 128.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[2].tex_coord.x - 192.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[2].tex_coord.y - 384.0f / 512.0f) < 1e-4f);
        CHECK(verts[0].color.r == 0.0f);
        CHECK(verts[0].color.g == 0.0f);
        CHECK(verts[0].color.b == 0.0f);
        CHECK(std::abs(verts[0].color.a - 0.8f) < 1e-4f);

        // Offscreen caster is culled cleanly.
        caster.footX = -500.0f;
        verts.clear();
        indices.clear();
        BattleAtmosphere::appendClassicSilhouetteQuad(caster, 512.0f, 512.0f, 1280.0f, 720.0f, verts, indices);
        CHECK(verts.empty());
        CHECK(indices.empty());
    }

    // 4. Paper 2.5D silhouette quad projects billboard onto terrain plane along (kPaperSunWorldPerZX, kPaperSunWorldPerZY).
    {
        int dummyTexToken = 1;
        BattlePaperSilhouetteCaster caster{};
        caster.texture = reinterpret_cast<SDL_Texture*>(&dummyTexToken);
        caster.srcRect = SDL_Rect{ 0, 0, 100, 200 };
        caster.anchor = Pointf{ 1000.0f, 800.0f, 0.0f };
        caster.paperRight = Pointf{ 1.0f, 0.0f, 0.0f };
        caster.left = -25.0f;
        caster.right = 25.0f;
        caster.top = 100.0f;
        caster.bottom = 0.0f;
        caster.opacity = 1.0f;

        BattleGroundQuad quad{};
        REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad(caster, 200.0f, 400.0f, quad));
        CHECK(std::abs(quad.wx[0] - (975.0f + 100.0f * BattleAtmosphere::kPaperSunWorldPerZX)) < 1e-3f);
        CHECK(std::abs(quad.wy90[0] - (800.0f + 100.0f * BattleAtmosphere::kPaperSunWorldPerZY)) < 1e-3f);
        CHECK(std::abs(quad.wx[3] - 975.0f) < 1e-3f);
        CHECK(std::abs(quad.wy90[3] - 800.0f) < 1e-3f);
        CHECK(std::abs(quad.u[1] - 0.5f) < 1e-4f);
        CHECK(std::abs(quad.v[2] - 0.5f) < 1e-4f);
    }

    // 5. Wall-to-wall blocking clips shadow rays before they bleed through a perpendicular partition,
    // and wallStripsOnly + maskMode omits RadialEllipse blobs while outputting opaque coverage alpha.
    {
        ChessBattlefieldDefinition bf;
        bf.id = 8;
        bf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
        auto setBldg = [&](int x, int y, int tile) {
            bf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + x)] =
                static_cast<std::int16_t>(tile * 2);
        };
        // Casting wall at (20,20); blocking tall partition at (20,19) is directly north, and (21,19) intercepts (+0.62, -1.24).
        setBldg(20, 20, 2186);
        setBldg(21, 19, 2186);
        setBldg(22, 19, 2186);
        // Add a tree so RadialEllipse is present before wallStripsOnly filtering.
        setBldg(24, 24, 1400);

        const auto plan = resolveBattlefieldBiomeKit(bf);
        REQUIRE(plan.has_value());
        const auto profile = BattleAtmosphere::profileForBattlefield(8);
        std::vector<BattleCastShadow> shadows;
        BattleAtmosphere::buildCastShadows(*plan, profile, Point{ 21, 20 }, 8, 8, shadows);
        // True 2D convex-polygon (SAT) interior overlap test between a WallStrip quad and blocker rect [rx0,rx1]x[ry0,ry1].
        auto quadIntersectsRectInterior = [](const BattleCastShadow& s, float rx0, float ry0, float rx1, float ry1) -> bool {
            const std::array<SDL_FPoint, 4> q{
                SDL_FPoint{ s.edgeX0, s.edgeY0 },
                SDL_FPoint{ s.edgeX0 + s.castDx, s.edgeY0 + s.castDy },
                SDL_FPoint{ s.edgeX1 + s.castDx, s.edgeY1 + s.castDy },
                SDL_FPoint{ s.edgeX1, s.edgeY1 },
            };
            const std::array<SDL_FPoint, 4> r{
                SDL_FPoint{ rx0, ry0 },
                SDL_FPoint{ rx1, ry0 },
                SDL_FPoint{ rx1, ry1 },
                SDL_FPoint{ rx0, ry1 },
            };
            auto separatedOnAxis = [&](float ax, float ay) {
                float qMin = 1e30f, qMax = -1e30f;
                for (const auto& p : q)
                {
                    const float proj = p.x * ax + p.y * ay;
                    qMin = std::min(qMin, proj);
                    qMax = std::max(qMax, proj);
                }
                float rMin = 1e30f, rMax = -1e30f;
                for (const auto& p : r)
                {
                    const float proj = p.x * ax + p.y * ay;
                    rMin = std::min(rMin, proj);
                    rMax = std::max(rMax, proj);
                }
                return qMax <= rMin + 1e-4f || rMax <= qMin + 1e-4f;
            };
            if (separatedOnAxis(1.0f, 0.0f) || separatedOnAxis(0.0f, 1.0f)) return false;
            for (std::size_t i = 0; i < 4; ++i)
            {
                const auto& a = q[i];
                const auto& b = q[(i + 1) % 4];
                const float nx = -(b.y - a.y);
                const float ny = b.x - a.x;
                const float len = std::hypot(nx, ny);
                if (len > 1e-6f && separatedOnAxis(nx / len, ny / len)) return false;
            }
            return true;
        };

        bool foundClippedStrip = false;
        for (const auto& s : shadows)
        {
            if (s.shape != BattleShadowShape::WallStrip) continue;
            if (s.edgeX0 >= 19.70f && s.edgeX1 <= 20.55f && s.edgeY0 >= 19.70f && s.edgeY1 <= 20.30f)
            {
                // Every emitted WallStrip (both under-wall tuck and sun-cast strip) from (20,20) must have
                // zero 2D interior overlap with the blocker at (21,19) ([20.78, 21.50] x [18.78, 19.22]).
                CHECK_FALSE(quadIntersectsRectInterior(s, 20.78f, 18.78f, 21.50f, 19.22f));
                if (!s.uniformBaseAlpha && std::abs(s.edgeX0 - 20.22f) < 0.05f
                    && s.castDx < 0.60f && std::abs(s.castDy) < 1.20f)
                {
                    foundClippedStrip = true;
                }
            }
        }
        CHECK(foundClippedStrip);

        // Classic counterexample regressions:
        // (a) East-strip counterexample: tall walls at (20,20), (20,21), and (21,19) — every emitted WallStrip
        //     from (20,20) must stay 2D-disjoint from (21,19) [20.78, 21.22] x [18.78, 19.22] including (20.785, 18.790).
        // (b) North-strip counterexample: tall walls at (20,20), (21,20), and (21,19) — every emitted WallStrip
        //     from (20,20) must stay 2D-disjoint from (21,19) and (21,20).
        {
            ChessBattlefieldDefinition classicCounterBf;
            classicCounterBf.id = 8;
            classicCounterBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
            auto setClassic = [&](int x, int y, int tile) {
                classicCounterBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + x)] =
                    static_cast<std::int16_t>(tile * 2);
            };
            setClassic(20, 20, 2186);
            setClassic(20, 21, 2186);
            setClassic(21, 19, 2186);
            const auto ccPlan = resolveBattlefieldBiomeKit(classicCounterBf);
            REQUIRE(ccPlan.has_value());
            std::vector<BattleCastShadow> ccShadows;
            BattleAtmosphere::buildCastShadows(*ccPlan, profile, Point{ 20, 20 }, 6, 6, ccShadows);
            int eastCastStripsChecked = 0;
            for (const auto& s : ccShadows)
            {
                if (s.shape != BattleShadowShape::WallStrip) continue;
                if (s.edgeX0 >= 19.70f && s.edgeX1 <= 20.55f && s.edgeY0 >= 19.70f && s.edgeY1 <= 20.55f)
                {
                    if (!s.uniformBaseAlpha && std::abs(s.edgeX0 - 20.22f) < 0.05f)
                    {
                        ++eastCastStripsChecked;
                    }
                    CHECK_FALSE(quadIntersectsRectInterior(s, 20.78f, 18.78f, 21.22f, 19.22f));
                    CHECK_FALSE(quadIntersectsRectInterior(s, 20.784f, 18.789f, 20.786f, 18.791f));
                }
            }
            CHECK(eastCastStripsChecked > 0);
        }
        {
            ChessBattlefieldDefinition classicNorthBf;
            classicNorthBf.id = 8;
            classicNorthBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
            auto setNorth = [&](int x, int y, int tile) {
                classicNorthBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + x)] =
                    static_cast<std::int16_t>(tile * 2);
            };
            setNorth(20, 20, 2186);
            setNorth(21, 20, 2186);
            setNorth(21, 19, 2186);
            const auto cnPlan = resolveBattlefieldBiomeKit(classicNorthBf);
            REQUIRE(cnPlan.has_value());
            std::vector<BattleCastShadow> cnShadows;
            BattleAtmosphere::buildCastShadows(*cnPlan, profile, Point{ 20, 20 }, 6, 6, cnShadows);
            int northCastStripsChecked = 0;
            for (const auto& s : cnShadows)
            {
                if (s.shape != BattleShadowShape::WallStrip) continue;
                if (s.edgeX0 >= 19.70f && s.edgeX1 <= 20.55f && s.edgeY0 >= 19.70f && s.edgeY1 <= 20.55f)
                {
                    if (!s.uniformBaseAlpha && std::abs(s.edgeY0 - 19.78f) < 0.05f)
                    {
                        ++northCastStripsChecked;
                    }
                    // Disjoint from (21,19) full cross/arm [20.78, 21.22] x [18.78, 19.50] and (21,20) [20.50, 21.22] x [19.50, 20.22].
                    CHECK_FALSE(quadIntersectsRectInterior(s, 20.78f, 18.78f, 21.22f, 19.50f));
                    CHECK_FALSE(quadIntersectsRectInterior(s, 20.50f, 19.78f, 21.22f, 20.22f));
                }
            }
            CHECK(northCastStripsChecked > 0);
        }

        // Concave Classic L-corner (20,24) with walls on E (21,24) and N (20,23) and open floor at NE (21,23)
        // emits inner armpit tuck and cast bridge strips so no bright gap appears at T/L junctions.
        {
            ChessBattlefieldDefinition cornerBf;
            cornerBf.id = 8;
            cornerBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
            auto setCorner = [&](int x, int y, int tile) {
                cornerBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + y * BiomeKitScenePlan::kGridSize + x)] =
                    static_cast<std::int16_t>(tile * 2);
            };
            setCorner(20, 24, 2186);
            setCorner(21, 24, 2186);
            setCorner(20, 23, 2186);
            const auto cornerPlan = resolveBattlefieldBiomeKit(cornerBf);
            REQUIRE(cornerPlan.has_value());
            std::vector<BattleCastShadow> cornerShadows;
            BattleAtmosphere::buildCastShadows(*cornerPlan, profile, Point{ 20, 24 }, 6, 6, cornerShadows);
            bool foundArmpitEastTuck = false;
            bool foundArmpitNorthTuck = false;
            bool foundArmpitEastCast = false;
            bool foundArmpitNorthCast = false;
            for (const auto& s : cornerShadows)
            {
                if (s.shape != BattleShadowShape::WallStrip) continue;
                if (s.uniformBaseAlpha && std::abs(s.edgeX0 - 20.0f) < 0.05f && std::abs(s.edgeY0 - 23.5f) < 0.05f && std::abs(s.edgeY1 - 24.0f) < 0.05f)
                {
                    foundArmpitEastTuck = true;
                }
                if (s.uniformBaseAlpha && std::abs(s.edgeY0 - 24.0f) < 0.05f && std::abs(s.edgeX0 - 20.22f) < 0.05f && std::abs(s.edgeX1 - 20.5f) < 0.05f)
                {
                    foundArmpitNorthTuck = true;
                }
                if (!s.uniformBaseAlpha && std::abs(s.edgeX0 - 20.22f) < 0.05f && std::abs(s.edgeY0 - 23.5f) < 0.05f && std::abs(s.edgeY1 - 23.78f) < 0.05f)
                {
                    foundArmpitEastCast = true;
                }
                if (!s.uniformBaseAlpha && std::abs(s.edgeY0 - 23.78f) < 0.05f && std::abs(s.edgeX0 - 20.22f) < 0.05f && std::abs(s.edgeX1 - 20.5f) < 0.05f)
                {
                    foundArmpitNorthCast = true;
                }
            }
            CHECK(foundArmpitEastTuck);
            CHECK(foundArmpitNorthTuck);
            CHECK(foundArmpitEastCast);
            CHECK(foundArmpitNorthCast);
        }

        std::vector<BattleGroundQuad> maskQuads;
        BattleAtmosphere::buildCastShadowQuads(shadows, profile, maskQuads, 1.0f, true, true);
        int expectedStrips = 0;
        for (const auto& s : shadows)
        {
            if (s.shape == BattleShadowShape::WallStrip) ++expectedStrips;
        }
        REQUIRE(static_cast<int>(maskQuads.size()) == expectedStrips);
        for (const auto& q : maskQuads)
        {
            CHECK(q.color.r == 0.0f);
            CHECK(q.color.g == 0.0f);
            CHECK(q.color.b == 0.0f);
            CHECK(std::abs(q.color.a - 1.0f) < 1e-4f);
        }
    }

    // 6. Paper 2.5D east-west wall run with unobstructed north face is NOT clipped by its east neighbor [21,22]x[20,21],
    // while partial blockers at (21,19) or (21,18) clip ONLY the occluded sub-strips while keeping open sub-strips full length.
    {
        auto makePaperWallBf = [](std::initializer_list<Point> walls) {
            ChessBattlefieldDefinition paperBf;
            paperBf.id = 8;
            paperBf.layers.assign(static_cast<std::size_t>(BiomeKitScenePlan::kCellCount * 2), 0);
            for (const Point p : walls)
            {
                paperBf.layers[static_cast<std::size_t>(BiomeKitScenePlan::kCellCount + p.y * BiomeKitScenePlan::kGridSize + p.x)] =
                    static_cast<std::int16_t>(2186 * 2);
            }
            return paperBf;
        };

        // 6a. Unobstructed run (20,20) + (21,20) emits 1 full unclipped strip for (20,20)'s north face.
        {
            const auto bfOpen = makePaperWallBf({ { 20, 20 }, { 21, 20 } });
            const auto planOpen = resolveBattlefieldBiomeKit(bfOpen);
            REQUIRE(planOpen.has_value());
            std::vector<BattleCastShadow> shadowsOpen;
            BattleAtmosphere::buildCastShadows(
                *planOpen, BattleAtmosphere::profileForBattlefield(8), Point{ 20, 20 }, 6, 6,
                shadowsOpen, {}, 0, BattleShadowLayout::Paper25D);
            const BattleCastShadow* north20 = nullptr;
            for (const auto& s : shadowsOpen)
            {
                if (s.shape == BattleShadowShape::WallStrip
                    && std::abs(s.edgeX0 - 20.0f) < 1e-4f
                    && std::abs(s.edgeX1 - 21.0f) < 1e-4f
                    && std::abs(s.edgeY0 - 20.0f) < 1e-4f)
                {
                    north20 = &s;
                    break;
                }
            }
            REQUIRE(north20 != nullptr);
            CHECK(std::abs(north20->castDx - 0.62f) < 1e-4f);
            CHECK(std::abs(north20->castDy - (-1.24f)) < 1e-4f);
        }

        // True 2D SAT intersection test verifying the ENTIRE emitted quad stays disjoint from blocker [bx, bx+1] x [by, by+1].
        auto assertQuadOutsidePaperBlocker = [](const BattleCastShadow& s, float bx, float by) {
            const std::array<SDL_FPoint, 4> q{
                SDL_FPoint{ s.edgeX0, s.edgeY0 },
                SDL_FPoint{ s.edgeX0 + s.castDx, s.edgeY0 + s.castDy },
                SDL_FPoint{ s.edgeX1 + s.castDx, s.edgeY1 + s.castDy },
                SDL_FPoint{ s.edgeX1, s.edgeY1 },
            };
            const std::array<SDL_FPoint, 4> r{
                SDL_FPoint{ bx, by },
                SDL_FPoint{ bx + 1.0f, by },
                SDL_FPoint{ bx + 1.0f, by + 1.0f },
                SDL_FPoint{ bx, by + 1.0f },
            };
            auto separated = [&](float ax, float ay) {
                float qMin = 1e30f, qMax = -1e30f;
                for (const auto& p : q)
                {
                    const float proj = p.x * ax + p.y * ay;
                    qMin = std::min(qMin, proj);
                    qMax = std::max(qMax, proj);
                }
                float rMin = 1e30f, rMax = -1e30f;
                for (const auto& p : r)
                {
                    const float proj = p.x * ax + p.y * ay;
                    rMin = std::min(rMin, proj);
                    rMax = std::max(rMax, proj);
                }
                return qMax <= rMin + 1e-4f || rMax <= qMin + 1e-4f;
            };
            bool overlaps = !(separated(1.0f, 0.0f) || separated(0.0f, 1.0f));
            for (std::size_t i = 0; overlaps && i < 4; ++i)
            {
                const auto& a = q[i];
                const auto& b = q[(i + 1) % 4];
                const float nx = -(b.y - a.y);
                const float ny = b.x - a.x;
                const float len = std::hypot(nx, ny);
                if (len > 1e-6f && separated(nx / len, ny / len)) overlaps = false;
            }
            CHECK_FALSE(overlaps);
        };

        // 6b. Corner blocker at (21,19): full 2D area of every sub-strip from (20,20)'s north face stays
        // strictly disjoint from [21,22]x[19,20], while left sub-strips over open ground stay full length.
        {
            const auto bfCorner = makePaperWallBf({ { 20, 20 }, { 21, 20 }, { 21, 19 } });
            const auto planCorner = resolveBattlefieldBiomeKit(bfCorner);
            REQUIRE(planCorner.has_value());
            std::vector<BattleCastShadow> shadowsCorner;
            BattleAtmosphere::buildCastShadows(
                *planCorner, BattleAtmosphere::profileForBattlefield(8), Point{ 20, 20 }, 6, 6,
                shadowsCorner, {}, 0, BattleShadowLayout::Paper25D);
            bool leftFullLength = false;
            bool rightClippedBeforeBlocker = false;
            for (const auto& s : shadowsCorner)
            {
                if (s.shape != BattleShadowShape::WallStrip || std::abs(s.edgeY0 - 20.0f) > 1e-4f) continue;
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 21.01f)
                {
                    assertQuadOutsidePaperBlocker(s, 21.0f, 19.0f);
                }
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 20.51f && std::abs(s.castDy - (-1.24f)) < 1e-4f)
                {
                    leftFullLength = true;
                }
                if (s.edgeX0 >= 20.49f && s.edgeX1 <= 20.76f)
                {
                    CHECK(s.edgeX1 + s.castDx <= 21.0001f);
                    CHECK(std::abs(s.castDy) < 0.60f);
                    rightClippedBeforeBlocker = true;
                }
            }
            CHECK(leftFullLength);
            CHECK(rightClippedBeforeBlocker);
        }

        // 6c. Distant partial blocker at (21,18): left sub-strip over open ground keeps full length,
        // while occluded right sub-strips clip with full 2D quad disjoint from [21,22]x[18,19].
        {
            const auto bfFar = makePaperWallBf({ { 20, 20 }, { 21, 20 }, { 21, 18 } });
            const auto planFar = resolveBattlefieldBiomeKit(bfFar);
            REQUIRE(planFar.has_value());
            std::vector<BattleCastShadow> shadowsFar;
            BattleAtmosphere::buildCastShadows(
                *planFar, BattleAtmosphere::profileForBattlefield(8), Point{ 20, 20 }, 6, 6,
                shadowsFar, {}, 0, BattleShadowLayout::Paper25D);
            bool leftFullLength = false;
            bool rightClipped = false;
            for (const auto& s : shadowsFar)
            {
                if (s.shape != BattleShadowShape::WallStrip || std::abs(s.edgeY0 - 20.0f) > 1e-4f) continue;
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 21.01f)
                {
                    assertQuadOutsidePaperBlocker(s, 21.0f, 18.0f);
                }
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 20.26f && std::abs(s.castDy - (-1.24f)) < 1e-4f)
                {
                    leftFullLength = true;
                }
                if (s.edgeX0 >= 20.24f && s.edgeX1 <= 21.01f && std::abs(s.castDy) < 1.10f)
                {
                    rightClipped = true;
                }
            }
            CHECK(leftFullLength);
            CHECK(rightClipped);
        }

        // 6d. Terrain-edge polygon clipping regression: verify buildCastShadowQuads output directly (not just
        // pre-clamp BattleCastShadow) so clipping against [0, 64] x [0, 64] never bends quads into blockers
        // and linearly interpolates UVs at clipped boundary vertices.
        {
            constexpr float kTileWF = 36.0f;
            constexpr float kGridF = static_cast<float>(BiomeKitScenePlan::kGridSize);
            constexpr float kStripUBase = 67.0f / 128.0f;
            constexpr float kStripUTip = 126.5f / 128.0f;
            auto groundQuadToGrid = [](const BattleGroundQuad& q, float elevPx) {
                std::array<SDL_FPoint, 4> pts{};
                for (std::size_t k = 0; k < 4; ++k)
                {
                    const float sum = (q.wy90[k] + elevPx * 2.0f) / kTileWF;
                    const float diff = q.wx[k] / kTileWF - kGridF;
                    pts[k] = { 0.5f * (sum + diff), 0.5f * (sum - diff) };
                }
                return pts;
            };
            auto groundQuadIntersectsRect = [&](const BattleGroundQuad& q, float elevPx, float rx0, float ry0, float rx1, float ry1) -> bool {
                const auto poly = groundQuadToGrid(q, elevPx);
                const std::array<SDL_FPoint, 4> r{
                    SDL_FPoint{ rx0, ry0 },
                    SDL_FPoint{ rx1, ry0 },
                    SDL_FPoint{ rx1, ry1 },
                    SDL_FPoint{ rx0, ry1 },
                };
                auto separated = [&](float ax, float ay) {
                    float qMin = 1e30f, qMax = -1e30f;
                    for (const auto& p : poly)
                    {
                        const float proj = p.x * ax + p.y * ay;
                        qMin = std::min(qMin, proj);
                        qMax = std::max(qMax, proj);
                    }
                    float rMin = 1e30f, rMax = -1e30f;
                    for (const auto& p : r)
                    {
                        const float proj = p.x * ax + p.y * ay;
                        rMin = std::min(rMin, proj);
                        rMax = std::max(rMax, proj);
                    }
                    return qMax <= rMin + 1e-4f || rMax <= qMin + 1e-4f;
                };
                if (separated(1.0f, 0.0f) || separated(0.0f, 1.0f)) return false;
                for (std::size_t i = 0; i < 4; ++i)
                {
                    const auto& a = poly[i];
                    const auto& b = poly[(i + 1) % 4];
                    const float nx = -(b.y - a.y);
                    const float ny = b.x - a.x;
                    const float len = std::hypot(nx, ny);
                    if (len > 1e-6f && separated(nx / len, ny / len)) return false;
                }
                return true;
            };

            const auto bfEdge = makePaperWallBf({ { 20, 1 }, { 21, 0 } });
            const auto planEdge = resolveBattlefieldBiomeKit(bfEdge);
            REQUIRE(planEdge.has_value());
            const auto edgeProfile = BattleAtmosphere::profileForBattlefield(8);

            // Classic: caster (20,1) + blocker (21,0) — north strip clips cleanly at y=0 without entering (21,0) or (20.79, 0.05).
            {
                std::vector<BattleCastShadow> shadows;
                BattleAtmosphere::buildCastShadows(
                    *planEdge, edgeProfile, Point{ 20, 1 }, 6, 6, shadows, {}, 0, BattleShadowLayout::ClassicIsometric);
                std::vector<BattleCastShadow> casterShadows;
                for (const auto& s : shadows)
                {
                    if (s.shape == BattleShadowShape::WallStrip
                        && s.edgeX0 >= 19.70f && s.edgeX1 <= 20.55f
                        && s.edgeY0 >= 0.70f && s.edgeY1 <= 1.55f)
                    {
                        casterShadows.push_back(s);
                    }
                }
                REQUIRE_FALSE(casterShadows.empty());
                for (const auto& s : casterShadows)
                {
                    CHECK(std::abs(s.elevationPx - 16.0f) < 1e-4f);
                }
                std::vector<BattleGroundQuad> quads;
                BattleAtmosphere::buildCastShadowQuads(casterShadows, edgeProfile, quads, 1.0f, true, true);
                REQUIRE_FALSE(quads.empty());
                for (const auto& q : quads)
                {
                    const auto poly = groundQuadToGrid(q, 16.0f);
                    for (std::size_t k = 0; k < 4; ++k)
                    {
                        CHECK(poly[k].x >= -1e-4f);
                        CHECK(poly[k].x <= kGridF + 1e-4f);
                        CHECK(poly[k].y >= -1e-4f);
                        CHECK(poly[k].y <= kGridF + 1e-4f);
                    }
                    CHECK_FALSE(groundQuadIntersectsRect(q, 16.0f, 20.78f, -0.22f, 21.22f, 0.22f));
                    CHECK_FALSE(groundQuadIntersectsRect(q, 16.0f, 20.789f, 0.049f, 20.791f, 0.051f));
                }

                // Specifically verify linear UV interpolation along y=0 on the north cast strip (y0=0.78, dy=-1.24).
                std::vector<BattleCastShadow> northOnly;
                for (const auto& s : casterShadows)
                {
                    if (!s.uniformBaseAlpha && std::abs(s.edgeY0 - 0.78f) < 1e-4f && std::abs(s.edgeY1 - 0.78f) < 1e-4f)
                    {
                        northOnly.push_back(s);
                    }
                }
                REQUIRE_FALSE(northOnly.empty());
                std::vector<BattleGroundQuad> northQuads;
                BattleAtmosphere::buildCastShadowQuads(northOnly, edgeProfile, northQuads, 1.0f, true, true);
                const float expectedCutU = kStripUBase + (kStripUTip - kStripUBase) * (0.78f / 1.24f);
                bool foundClippedY0Vertex = false;
                for (const auto& q : northQuads)
                {
                    const auto poly = groundQuadToGrid(q, 16.0f);
                    for (std::size_t k = 0; k < 4; ++k)
                    {
                        if (std::abs(poly[k].y) < 1e-4f)
                        {
                            CHECK(std::abs(q.u[k] - expectedCutU) < 1e-3f);
                            foundClippedY0Vertex = true;
                        }
                    }
                }
                CHECK(foundClippedY0Vertex);
            }

            // Paper 2.5D: caster (20,1) + blocker (21,0) — rendered quads stay disjoint from [21,22]x[0,1] and (21.05, 0.10).
            {
                std::vector<BattleCastShadow> shadows;
                BattleAtmosphere::buildCastShadows(
                    *planEdge, edgeProfile, Point{ 20, 1 }, 6, 6, shadows, {}, 0, BattleShadowLayout::Paper25D);
                std::vector<BattleCastShadow> casterShadows;
                for (const auto& s : shadows)
                {
                    if (s.shape == BattleShadowShape::WallStrip
                        && s.edgeX0 >= 19.99f && s.edgeX1 <= 21.01f
                        && s.edgeY0 >= 0.99f && s.edgeY1 <= 2.01f)
                    {
                        casterShadows.push_back(s);
                    }
                }
                REQUIRE_FALSE(casterShadows.empty());
                for (const auto& s : casterShadows)
                {
                    CHECK(s.elevationPx == 0.0f);
                }
                std::vector<BattleGroundQuad> quads;
                BattleAtmosphere::buildCastShadowQuads(casterShadows, edgeProfile, quads, 1.0f, true, true);
                REQUIRE_FALSE(quads.empty());
                const float expectedCutU = kStripUBase + (kStripUTip - kStripUBase) * (1.0f / 1.24f);
                bool foundClippedY0Vertex = false;
                for (const auto& q : quads)
                {
                    const auto poly = groundQuadToGrid(q, 0.0f);
                    for (std::size_t k = 0; k < 4; ++k)
                    {
                        CHECK(poly[k].x >= -1e-4f);
                        CHECK(poly[k].x <= kGridF + 1e-4f);
                        CHECK(poly[k].y >= -1e-4f);
                        CHECK(poly[k].y <= kGridF + 1e-4f);
                        if (std::abs(poly[k].y) < 1e-4f && poly[k].x > 20.4f && poly[k].x <= 21.001f)
                        {
                            CHECK(std::abs(q.u[k] - expectedCutU) < 1e-3f);
                            foundClippedY0Vertex = true;
                        }
                    }
                    CHECK_FALSE(groundQuadIntersectsRect(q, 0.0f, 21.0f, 0.0f, 22.0f, 1.0f));
                    CHECK_FALSE(groundQuadIntersectsRect(q, 0.0f, 21.049f, 0.099f, 21.051f, 0.101f));
                }
                CHECK(foundClippedY0Vertex);
            }

            // Paper 2.5D wall sitting directly on y=0 casting strictly into y<0 produces zero north-strip quads.
            {
                const auto bfBoundary = makePaperWallBf({ { 20, 0 } });
                const auto planBoundary = resolveBattlefieldBiomeKit(bfBoundary);
                REQUIRE(planBoundary.has_value());
                std::vector<BattleCastShadow> shadows;
                BattleAtmosphere::buildCastShadows(
                    *planBoundary, edgeProfile, Point{ 20, 0 }, 6, 6, shadows, {}, 0, BattleShadowLayout::Paper25D);
                std::vector<BattleCastShadow> northOnly;
                for (const auto& s : shadows)
                {
                    if (s.shape == BattleShadowShape::WallStrip
                        && std::abs(s.edgeY0) < 1e-4f && std::abs(s.edgeY1) < 1e-4f)
                    {
                        northOnly.push_back(s);
                    }
                }
                REQUIRE_FALSE(northOnly.empty());
                std::vector<BattleGroundQuad> quads;
                BattleAtmosphere::buildCastShadowQuads(northOnly, edgeProfile, quads, 1.0f, true, true);
                CHECK(quads.empty());
            }
        }
    }

    // 7. Pixel-level non-stacking regression: two identical overlapping 50%-opacity casters produce
    // the exact same resolved shadow color as a single 50%-opacity caster (no double-darkening).
    {
        // Software renderer cleanly rejects custom blend modes (triggers graceful fallback without black screen).
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> swSurf{
            SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface };
        REQUIRE(swSurf);
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> swRenderer{
            SDL_CreateSoftwareRenderer(swSurf.get()), SDL_DestroyRenderer };
        REQUIRE(swRenderer);
        CHECK_FALSE(SDL_SetRenderDrawBlendMode(swRenderer.get(), BattleAtmosphere::shadowMaskTintBlend()));

        if (SDL_InitSubSystem(SDL_INIT_VIDEO))
        {
            SDL_Window* win = nullptr;
            SDL_Renderer* ren = nullptr;
            if (SDL_CreateWindowAndRenderer("shadow_test", 16, 16, SDL_WINDOW_HIDDEN, &win, &ren) && win && ren)
            {
                const char* driverName = SDL_GetRendererName(ren);
                const bool isHardware = driverName && std::string_view(driverName) != "software";
                if (isHardware)
                {
                    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> sceneTex{
                        SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 16, 16),
                        SDL_DestroyTexture };
                    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> shadowBuf{
                        SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 16, 16),
                        SDL_DestroyTexture };
                    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> casterTex{
                        SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 4, 4),
                        SDL_DestroyTexture };
                    REQUIRE(sceneTex);
                    REQUIRE(shadowBuf);
                    REQUIRE(casterTex);
                    std::array<std::uint8_t, 4 * 4 * 4> whitePx{};
                    whitePx.fill(255);
                    REQUIRE(SDL_UpdateTexture(casterTex.get(), nullptr, whitePx.data(), 4 * 4));
                    REQUIRE(SDL_SetRenderDrawBlendMode(ren, BattleAtmosphere::shadowMaskTintBlend()));
                    REQUIRE(SDL_SetRenderDrawBlendMode(ren, BattleAtmosphere::shadowMaskLiftBlend()));
                    REQUIRE(SDL_SetTextureBlendMode(casterTex.get(), BattleAtmosphere::shadowMaskAccumBlend()));

                    auto renderWithOverlapCount = [&](int drawCount) -> SDL_Color {
                        REQUIRE(SDL_SetRenderTarget(ren, sceneTex.get()));
                        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
                        SDL_SetRenderDrawColor(ren, 200, 180, 140, 255);
                        SDL_RenderClear(ren);

                        REQUIRE(SDL_SetRenderTarget(ren, shadowBuf.get()));
                        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
                        SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
                        SDL_RenderClear(ren);

                        const SDL_FColor halfAlpha{ 0.0f, 0.0f, 0.0f, 0.5f };
                        const std::array<SDL_Vertex, 4> quad{
                            SDL_Vertex{ { 2.0f, 2.0f }, halfAlpha, { 0.0f, 0.0f } },
                            SDL_Vertex{ { 14.0f, 2.0f }, halfAlpha, { 1.0f, 0.0f } },
                            SDL_Vertex{ { 14.0f, 14.0f }, halfAlpha, { 1.0f, 1.0f } },
                            SDL_Vertex{ { 2.0f, 14.0f }, halfAlpha, { 0.0f, 1.0f } },
                        };
                        const std::array<int, 6> idx{ 0, 1, 2, 0, 2, 3 };
                        for (int k = 0; k < drawCount; ++k)
                        {
                            REQUIRE(SDL_RenderGeometry(
                                ren, casterTex.get(), quad.data(), 4, idx.data(), 6));
                        }

                        // Resolve and multiply once onto sceneTex.
                        SDL_SetRenderDrawBlendMode(ren, BattleAtmosphere::shadowMaskTintBlend());
                        SDL_SetRenderDrawColor(ren, 120, 130, 160, 255);
                        SDL_RenderFillRect(ren, nullptr);
                        SDL_SetRenderDrawBlendMode(ren, BattleAtmosphere::shadowMaskLiftBlend());
                        SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
                        SDL_RenderFillRect(ren, nullptr);

                        REQUIRE(SDL_SetRenderTarget(ren, sceneTex.get()));
                        SDL_SetTextureBlendMode(shadowBuf.get(), SDL_BLENDMODE_MOD);
                        REQUIRE(SDL_RenderTexture(ren, shadowBuf.get(), nullptr, nullptr));

                        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> readback{
                            SDL_RenderReadPixels(ren, nullptr), SDL_DestroySurface };
                        REQUIRE(readback);
                        Uint8 r{}, g{}, b{}, a{};
                        REQUIRE(SDL_ReadSurfacePixel(readback.get(), 8, 8, &r, &g, &b, &a));
                        return { r, g, b, a };
                    };

                    const SDL_Color oneCaster = renderWithOverlapCount(1);
                    const SDL_Color twoOverlapping = renderWithOverlapCount(2);
                    // One 50%-opacity caster visibly darkens (200, 180, 140) -> ~(147, 136, 114).
                    CHECK(oneCaster.r < 175);
                    CHECK(oneCaster.r > 120);
                    // Two identical overlapping 50%-opacity casters must NOT double-darken.
                    CHECK(twoOverlapping.r == oneCaster.r);
                    CHECK(twoOverlapping.g == oneCaster.g);
                    CHECK(twoOverlapping.b == oneCaster.b);
                }
                SDL_DestroyRenderer(ren);
                SDL_DestroyWindow(win);
            }
        }
    }

    // 8. Deterministic multi-frame prop animation cycles cleanly at 7.5 fps across phases and past 10 hours.
    {
        CHECK(BattleSceneRenderMath::cyclicPropFrameIndex(1, 5.0, 3) == 0);
        CHECK(BattleSceneRenderMath::cyclicPropFrameIndex(6, 0.0, 0) == 0);
        CHECK(BattleSceneRenderMath::cyclicPropFrameIndex(6, 0.2, 0) == 1);
        CHECK(BattleSceneRenderMath::cyclicPropFrameIndex(6, 0.0, 2) == 2);
        CHECK(BattleSceneRenderMath::cyclicPropFrameIndex(6, 0.0, -1) == 5);
        // 10+ hours (40000 s) stays bounded in [0, 5] and advances deterministically by +1 frame after 1/7.5 s.
        const int fLong = BattleSceneRenderMath::cyclicPropFrameIndex(6, 40000.0, 4);
        const int fLongNext = BattleSceneRenderMath::cyclicPropFrameIndex(6, 40000.0 + (1.0 / 7.5), 4);
        CHECK(fLong >= 0);
        CHECK(fLong < 6);
        CHECK(fLongNext == (fLong + 1) % 6);
    }

    // 9. Procedural arena biomeArchetype overrides numeric battlefield ID for atmosphere lighting selection.
    {
        ChessBattlefieldDefinition caveDef;
        caveDef.id = 901;
        caveDef.biomeArchetype = ChessBattlefieldBiomeArchetype::MountainCave;
        const auto caveProfile = BattleAtmosphere::profileForBattlefield(caveDef);
        CHECK(caveProfile.preset == BattleAtmospherePreset::TreasureCavern);
        CHECK_FALSE(caveProfile.enableCloudShadows);
        CHECK(caveProfile.weather == BattleWeatherKind::CavernDust);

        ChessBattlefieldDefinition palaceDef;
        palaceDef.id = 900;
        palaceDef.biomeArchetype = ChessBattlefieldBiomeArchetype::PalaceCourtyard;
        const auto palaceProfile = BattleAtmosphere::profileForBattlefield(palaceDef);
        CHECK(palaceProfile.preset == BattleAtmospherePreset::SunlitCourtyard);
        CHECK(palaceProfile.enableCloudShadows);

        ChessBattlefieldDefinition autoCave;
        autoCave.id = 16;
        autoCave.biomeArchetype = ChessBattlefieldBiomeArchetype::Auto;
        CHECK(BattleAtmosphere::profileForBattlefield(autoCave).preset == BattleAtmospherePreset::TreasureCavern);
    }
}
