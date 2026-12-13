#include "BattleAtmosphere.h"
#include "BattleAtmosphereRenderer.h"
#include "BattleSceneRenderMath.h"
#include "BattlefieldData.h"
#include "BiomeKit.h"
#include "Camera.h"
#include "CaveArt.h"
#include "ChessBattleMapCatalog.h"
#include "PaperSky.h"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <memory>
#include <numbers>
#include <string_view>

using namespace KysChess;

TEST_CASE("Paper sky follows the atmosphere preset", "[chess][atmosphere]")
{
    using enum BattleAtmospherePreset;
    for (auto preset : { SunlitCourtyard, ForestBreeze, TempleHall })
        CHECK(PaperSky::modeForPreset(preset) == PaperSky::SkyMode::Day);
    CHECK(PaperSky::modeForPreset(BambooHermitage) == PaperSky::SkyMode::Spring);
    CHECK(PaperSky::modeForPreset(SnowMountain) == PaperSky::SkyMode::Winter);
    CHECK(PaperSky::modeForPreset(PalaceFinale) == PaperSky::SkyMode::Palace);
    CHECK(PaperSky::modeForPreset(SunsetRidge) == PaperSky::SkyMode::Dusk);
    CHECK(PaperSky::modeForPreset(TreasureCavern) == PaperSky::SkyMode::Cavern);
    const auto fog = PaperSky::horizonColor(PaperSky::SkyMode::Cavern);
    CHECK(std::max({fog.r, fog.g, fog.b}) < 48);
    CHECK(PaperSky::modeForPreset(MistyMountainRain) == PaperSky::SkyMode::Mist);
}

TEST_CASE("Garden shafts land on the lit ground and observatory lamps retain their colors at milestones", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    plan.at(31, 30).foregroundPrimary = {BiomeKitPack::ChessHubs, ChessHubKitSprite::kPeachTree};
    std::vector<BattleCastShadow> shadows;
    std::vector<BattleGroundQuad> pools, shafts;
    const auto garden = BattleAtmosphere::profileForSubMap(1006, BiomeThemeOverride::PeachValley, false);
    CHECK(PaperSky::modeForPreset(garden.preset) == PaperSky::SkyMode::Peach);
    for (auto layout : {BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D})
    {
        BattleAtmosphere::buildCastShadows(plan, garden, {32, 32}, 8, 8, shadows, {}, 0, layout);
        BattleAtmosphere::buildStageLights(shadows, garden, 1.0, pools, shafts);
        REQUIRE(pools.size() == 1);
        REQUIRE(shafts.size() == 1);
        const auto& beam = shafts.front();
        const auto sun = garden.sun.worldShadowPerZ();
        CHECK(std::abs(beam.wx[2] + beam.wx[3] - pools[0].wx[0] - pools[0].wx[2]) < .002f);
        CHECK(std::abs(beam.wy90[2] + beam.wy90[3] - pools[0].wy90[0] - pools[0].wy90[2]) < .002f);
        CHECK(std::abs((beam.wx[2] + beam.wx[3] - beam.wx[0] - beam.wx[1]) * .5f - sun.x * beam.topZ) < .002f);
        CHECK(std::abs((beam.wx[0] + beam.wx[1]) * .5f - (31 - 30 + 64) * 36.f) < .002f);
        const float lift = layout == BattleShadowLayout::ClassicIsometric ? kClassicTileCenterOffsetPx : 0.f;
        CHECK(std::abs((beam.wy90[0] + beam.wy90[1]) * .5f - (31 + 30) * 36.f + 2 * lift) < .002f);
        plan.at(33, 29).foregroundPrimary = {BiomeKitPack::PalaceEstate, PalaceKitSprite::kExtWallBase};
        BattleAtmosphere::buildCastShadows(plan, garden, {32, 32}, 8, 8, shadows, {}, 0, layout);
        BattleAtmosphere::buildStageLights(shadows, garden, 1.0, pools, shafts);
        CHECK(pools.empty());
        CHECK(shafts.empty());
        plan.at(33, 29).foregroundPrimary = {};
    }
    const auto night = BattleAtmosphere::profileForSubMap(1007, BiomeThemeOverride::StarTerrace, true);
    CHECK(PaperSky::modeForPreset(night.preset) == PaperSky::SkyMode::Moon);
    CHECK(night.sunShaftAlpha == 0);
    plan.at(31, 30).foregroundPrimary = {BiomeKitPack::ChessHubs, ChessHubKitSprite::kArmillary};
    plan.at(32, 32).foregroundPrimary = {BiomeKitPack::ChessHubs, ChessHubKitSprite::kStarLamp};
    BattleAtmosphere::buildCastShadows(plan, night, {32, 32}, 8, 8, shadows);
    BattleAtmosphere::buildStageLights(shadows, night, 0, pools, shafts);
    CHECK(shafts.empty());
    CHECK(std::ranges::any_of(pools, [](const auto& q) { return q.color.b > q.color.r; }));
    CHECK(std::ranges::any_of(pools, [](const auto& q) { return q.color.r > q.color.b; }));
    CHECK(BattleAtmosphere::silhouetteOpacity(plan.at(32, 32).foregroundPrimary, night) == 0.f);
    BattleAtmosphere::buildCastShadowQuads(shadows, night, pools, 1, true, true);
    CHECK(pools.size() == 2);
}

TEST_CASE("Hall fixtures keep indoor lighting while generated courtyards remain open", "[chess][atmosphere]")
{
    using enum BiomeThemeOverride;
    for (const auto theme : {None, SpringBamboo, JiangnanRiverside, PeachValley, SongshanAutumn,
        StarTerrace, SnowPeak, PalaceFinale, SanctumGauntlet})
    {
        for (int id : {20, 23})
        {
            const auto hall = BattleAtmosphere::profileForBattlefield(ChessBattlefieldDefinition{.id = id}, theme, false);
            CHECK(hall.indoorFill.has_value());
            CHECK(hall.weather == BattleWeatherKind::TempleIncense);
            CHECK_FALSE(hall.enableDynamicWeatherCycle);
            CHECK(hall.sunShaftAlpha == 0);
        }
        const auto yard = BattleAtmosphere::profileForBattlefield(ChessBattlefieldDefinition{
            .id = 23, .biomeArchetype = ChessBattlefieldBiomeArchetype::PalaceCourtyard}, theme, false);
        CHECK_FALSE(yard.indoorFill.has_value());
    }
}

TEST_CASE("The Sanctum uses open sky on the river and room lighting only under cover", "[chess][atmosphere]")
{
    constexpr auto theme = BiomeThemeOverride::SanctumGauntlet;
    const auto river = BattleAtmosphere::profileForBattlefield(
        ChessBattlefieldDefinition{.id = ChessRiversideMap::BattlefieldId}, theme, true);
    CHECK(river.preset == BattleAtmospherePreset::SanctumGorge);
    CHECK(PaperSky::modeForPreset(river.preset) == PaperSky::SkyMode::Gorge);
    CHECK(BattleAtmosphere::ambientLayer(river, 0, 0).repeat);
    CHECK(river.sunShaftAlpha == 0);
    for (const auto& cave : {BattleAtmosphere::profileForSubMap(1005, theme, true),
             BattleAtmosphere::profileForBattlefield(ChessBattlefieldDefinition{.id = 16}, theme, true)})
    {
        CHECK(cave.preset == BattleAtmospherePreset::TreasureCavern);
        CHECK_FALSE(BattleAtmosphere::ambientLayer(cave, 0, 0).repeat);
    }
}

TEST_CASE("Cave atlas tiles have visible interiors and transparent gutters", "[chess][atmosphere]")
{
    using namespace CaveArt;
    const auto pixels = generateAtlas();
    REQUIRE(pixels.size() == width * height * 4);
    for (const auto tile : {Water, Ripple, Mist, Torch, Lantern, Crescent})
    {
        CAPTURE(tile);
        bool content = false, bleed = false;
        for (int y = 0; y < CaveArt::size; ++y)
            for (int x = 0; x < CaveArt::size; ++x)
            {
                const int i = 4 * ((top(tile) + y) * width + left(tile) + x);
                if (!pixels[i + 3]) continue;
                if (x == 0 || y == 0 || x == CaveArt::size - 1 || y == CaveArt::size - 1) bleed = true;
                content |= pixels[i] || pixels[i + 1] || pixels[i + 2];
            }
        CHECK(content);
        CHECK_FALSE(bleed);
    }
    auto opacity = [&](Tile tile, int dy) {
        const int x = left(tile) + CaveArt::size / 2;
        const int y = top(tile) + int((1 - mountHeight) * CaveArt::size) + dy;
        return pixels[4 * (y * width + x) + 3];
    };
    CHECK(opacity(Crescent, 0) == 255);
    CHECK(opacity(Lantern, -48) == 255);
    CHECK(opacity(Torch, 40) == 255);
}

TEST_CASE("Spring drops face the rotating camera and reflections stay near the water", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.caveChambers.push_back({20, 20});
    BattleAtmosphereProfile profile;
    profile.caveStyle = CaveStyle::Spring;
    std::vector<BattleGroundQuad> details;
    const Pointf center{2304, 1440, 0};
    for (const auto offset : {Pointf{300, 0, 200}, Pointf{0, 300, 200}, Pointf{-300, 0, 200}})
    {
        Camera camera(center + offset, center, 1280, 720, 50, 8);
        BattleAtmosphere::buildCaveDetails(plan, BattleShadowLayout::Paper25D, profile, 0, camera.right(), details);
        REQUIRE(details.size() == 4);
        const auto& drop = details.back();
        REQUIRE(drop.topZ > drop.bottomZ);
        REQUIRE(drop.bottomZ > 0);
        const auto a = camera.project({drop.wx[0], drop.wy90[0], drop.topZ});
        const auto b = camera.project({drop.wx[1], drop.wy90[1], drop.topZ});
        CHECK(b.x - a.x > 1);
        CHECK(drop.wx[0] + drop.wx[1] == 2 * center.x);
        CHECK(drop.wy90[0] + drop.wy90[1] == 2 * center.y);
    }
    const Color base{100, 100, 100, 87};
    const auto nearPool = BattleAtmosphere::springReflection(base, center, plan.caveChambers, 0);
    CHECK(nearPool.g > base.g);
    CHECK(nearPool.b > base.b);
    CHECK(nearPool.a == base.a);
    CHECK(BattleAtmosphere::springReflection(base, {0, 0, 0}, plan.caveChambers, 0).g == base.g);
}

TEST_CASE("Cave ceilings stay dark without changing the fighter occlusion alpha", "[chess][atmosphere]")
{
    for (auto style : {CaveStyle::Torch, CaveStyle::Skylight, CaveStyle::Spring, CaveStyle::Observatory, CaveStyle::Volcanic})
    {
        for (auto alpha : {87, 255})
        {
            const auto rock = BattleAtmosphere::caveRockLight({255, 255, 255, std::uint8_t(alpha)}, style);
            CHECK((rock.r > rock.g) == (style == CaveStyle::Volcanic));
            const auto cap = BattleAtmosphere::caveCapLight(rock);
            CHECK(cap.a == alpha);
            CHECK(cap.r < rock.r);
            CHECK(cap.g < rock.g);
            CHECK(cap.b < rock.b);
        }
    }
}

TEST_CASE("Cave themes preserve the narrow passage and place lights in open chambers", "[chess][atmosphere]")
{
    using enum BiomeThemeOverride;
    ChessBattlefieldDefinition cave{.id = 16};
    cave.layers.resize(2 * BiomeKitScenePlan::kCellCount);
    // Two chambers joined by a narrow passage.
    for (int y = 20; y <= 28; ++y)
        for (int x = 16; x <= 44; ++x)
            if (x <= 24 || x >= 36 || y == 24)
                cave.layers[y * BiomeKitScenePlan::kGridSize + x] = 1859 * 2;

    for (auto archetype : {ChessBattlefieldBiomeArchetype::Auto, ChessBattlefieldBiomeArchetype::MountainCave})
    {
        cave.biomeArchetype = archetype;
        const BattlefieldData terrain(&cave);
        auto checkPassage = [&](const BiomeKitScenePlan& plan) {
            for (int x = 16; x <= 44; ++x)
                for (int y = 23; y <= 25; ++y)
                {
                    CAPTURE(x, y);
                    const bool open = x <= 24 || x >= 36 || y == 24;
                    CHECK(terrain.canWalk(x, y) == open);
                    CHECK(plan.at(x, y).occupied == !open);
                    CHECK(BattleSceneRenderMath::isBiomeKitCaveRock(plan.at(x, y)) == !open);
                }
        };
        for (auto theme : {SpringBamboo, PeachValley, SnowPeak})
        {
            const auto plan = resolveBattlefieldBiomeKit(cave, theme);
            REQUIRE(plan);
            checkPassage(*plan);
            CHECK(plan->mountedLights.empty());
            CHECK(std::ranges::none_of(plan->cells, [](const auto& c) { return c.caveLightEdge > 0; }));
            REQUIRE(plan->caveChambers.size() == 2);
            const auto profile = BattleAtmosphere::profileForBattlefield(cave, theme, true);
            CHECK(profile.indoorFill.has_value());
            CHECK(profile.weather == BattleWeatherKind::CavernDust);
            CHECK_FALSE(profile.enableDynamicWeatherCycle);
            for (auto layout : {BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D})
            {
                std::vector<BattleGroundQuad> pools, shafts;
                BattleAtmosphere::appendSceneLights(*plan, layout, profile, 1.5, pools, shafts);
                REQUIRE(pools.size() == 2);
                REQUIRE(shafts.size() == 2);
                const float lift = layout == BattleShadowLayout::ClassicIsometric ? kClassicTileCenterOffsetPx : 0.f;
                for (size_t i = 0; i < shafts.size(); ++i)
                {
                    const auto& beam = shafts[i];
                    const auto cell = plan->caveChambers[i];
                    CHECK((cell.x <= 24 || cell.x >= 36));
                    CHECK_FALSE(plan->at(cell.x, cell.y).occupied);
                    CHECK(beam.topZ > 0);
                    CHECK(beam.color.a > 0);
                    CHECK((beam.color.b > beam.color.r) == (theme == SnowPeak));
                    CHECK(std::abs((beam.wx[2] + beam.wx[3]) * .5f - (cell.x - cell.y + 64) * 36.f) < .002f);
                    CHECK(std::abs((beam.wy90[2] + beam.wy90[3]) * .5f - (cell.x + cell.y) * 36.f + 2 * lift) < .002f);
                    CHECK(std::abs(beam.wx[2] + beam.wx[3] - pools[i].wx[0] - pools[i].wx[2]) < .002f);
                    CHECK(std::abs(beam.wy90[2] + beam.wy90[3] - pools[i].wy90[0] - pools[i].wy90[2]) < .002f);
                }
            }
        }
        for (auto theme : {None, JiangnanRiverside, SongshanAutumn, PalaceFinale, StarTerrace, SanctumGauntlet})
        {
            const auto plan = resolveBattlefieldBiomeKit(cave, theme);
            REQUIRE(plan);
            checkPassage(*plan);
            CHECK(plan->caveChambers.empty() == (theme != JiangnanRiverside));
            CHECK(plan->mountedLights.empty() == (theme == SanctumGauntlet));
            if (theme == SanctumGauntlet)
                CHECK(std::ranges::none_of(plan->cells, [](const auto& c) { return c.caveLightEdge > 0; }));
            CHECK(std::ranges::all_of(plan->cells, [&](const auto& c) {
                return !BattleSceneRenderMath::isBiomeKitCaveRock(c)
                    || BattleSceneRenderMath::usesSanctumBasalt(c) == (theme == SanctumGauntlet);
            }));
            const auto profile = BattleAtmosphere::profileForBattlefield(cave, theme, false);
            CHECK(profile.sunShaftAlpha == 0);
            CHECK(plan->mountedLightSprite.valid() == (theme == StarTerrace || theme == JiangnanRiverside));
            if (plan->mountedLightSprite.valid())
                CHECK(std::ranges::contains(plan->requiredPacks, plan->mountedLightSprite.pack));
            for (auto layout : {BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D})
            {
                std::vector<BattleGroundQuad> pools, shafts, details;
                BattleAtmosphere::appendSceneLights(*plan, layout, profile, 1.5, pools, shafts);
                CHECK(shafts.empty());
                REQUIRE(pools.size() == plan->mountedLights.size() + plan->caveChambers.size());
                for (size_t i = 0; i < plan->mountedLights.size(); ++i)
                {
                    const auto [cell, spill] = plan->mountedLights[i];
                    const auto anchor = BattleAtmosphere::beaconAnchor(plan->at(cell.x, cell.y), spill, layout);
                    const bool paper = layout == BattleShadowLayout::Paper25D;
                    CHECK(anchor.x == (spill.x - spill.y) * 18.f);
                    CHECK(anchor.y == 18.f);
                    CHECK(anchor.z == CaveArt::mountHeight * (paper ? 84.f : 88.f));
                    const auto& q = pools[plan->caveChambers.size() + i];
                    const int other = spill.x ? 3 : 1;
                    CHECK((q.wx[0] + q.wx[other]) * .5f == (64 + cell.x - cell.y) * 36.f + anchor.x);
                    CHECK((q.wy90[0] + q.wy90[other]) * .5f ==
                        (cell.x + cell.y) * 36.f + anchor.y - (paper ? 0.f : 2 * kClassicTileCenterOffsetPx));
                }
                BattleAtmosphere::buildCaveDetails(*plan, layout, profile, 1.5, {1, 0, 0}, details);
                if (theme == JiangnanRiverside)
                {
                    CHECK(profile.caveStyle == CaveStyle::Spring);
                    CHECK(pools.front().color.g > pools.front().color.r);
                    CHECK(pools.back().color.r > pools.back().color.g);
                    CHECK(details.size() == 8);
                }
                else if (theme == SanctumGauntlet)
                {
                    CHECK(profile.caveStyle == CaveStyle::Volcanic);
                    CHECK(details.empty());
                    CHECK(pools.empty());
                    CHECK(profile.weather == BattleWeatherKind::CavernDust);
                    CHECK(profile.particleCount > 0);
                    CHECK(BattleAtmosphere::profileForBattlefield(cave, theme, true).particleCount > profile.particleCount);
                }
                else
                {
                    CHECK(details.empty());
                    CHECK((pools.front().color.b > pools.front().color.r) == (theme == StarTerrace));
                }
            }
        }
    }
}

TEST_CASE("Room light clamps on both sides of the map in Classic and Paper", "[chess][atmosphere]")
{
    const BattleAmbientLayer layer{.repeat = false};
    constexpr int size = BattleAtmosphere::kAmbientTextureSize;
    std::vector<std::uint8_t> rgba(size * size * 4);
    rgba[0] = 255;
    CHECK(layer.sample(rgba, {-50, -20}).r == 1);
    CHECK(layer.sample(rgba, {layer.width + 50, -20}).r == 0);
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    BattleAtmosphere::appendAmbientGeometry(layer, layer.width + 120, layer.height + 80, -50, -20, vertices, indices);
    REQUIRE(vertices.size() == 9 * 4);
    CHECK(indices.size() == 9 * 6);
    for (const auto& v : vertices)
    {
        CHECK(v.tex_coord.x == std::clamp((v.position.x - 50) / layer.width, 0.f, 1.f));
        CHECK(v.tex_coord.y == std::clamp((v.position.y - 20) / layer.height, 0.f, 1.f));
    }
}

TEST_CASE("Indoor bounce follows the room, not the weather or the space beyond a solid wall", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    for (int x = 20; x <= 44; ++x)
        for (int y = 20; y <= 44; ++y)
            plan.at(x, y).ground = {BiomeKitPack::MountainCave, CaveKitSprite::kGroundCaveFloorBase};
    const auto cave = BattleAtmosphere::profileForBattlefield(16);
    REQUIRE(cave.indoorFill);
    const auto layer = BattleAtmosphere::ambientLayer(cave, 1032, 1);
    auto rgba = BattleAtmosphere::generateRoomLightRgba(plan, cave);
    auto sample = [&](int x) { return layer.sample(rgba, {36.f * (32 + x), 36.f * (32 + x)}).r; };
    CHECK(sample(32) > sample(21));
    CHECK(sample(21) > sample(17));
    CHECK(sample(32) == BattleAtmosphere::ambientLayer(cave, 0, 0).sample(rgba, {2304, 2304}).r);
    CHECK(sample(17) == layer.sample(rgba, {2304, -2304}).r);
    CHECK(sample(17) == layer.sample(rgba, {2304 + BattleAmbientLayer::width, 2304}).r);

    const auto chamber = sample(30);
    for (int y = 20; y <= 44; ++y) plan.at(32, y).occupied = true;
    rgba = BattleAtmosphere::generateRoomLightRgba(plan, cave);
    const auto byWall = sample(30);
    CHECK(byWall < chamber);
    for (int x = 33; x <= 44; ++x)
        for (int y = 20; y <= 44; ++y) plan.at(x, y).ground = {};
    rgba = BattleAtmosphere::generateRoomLightRgba(plan, cave);
    CHECK(sample(30) == byWall);

    auto basalt = cave;
    basalt.caveStyle = CaveStyle::Volcanic;
    rgba = BattleAtmosphere::generateRoomLightRgba(plan, basalt);
    CHECK(sample(30) > byWall);
    CHECK(sample(30) < chamber);
}

TEST_CASE("Fixture pools stay under their sprite as the campaign sun changes", "[chess][atmosphere]")
{
    using enum BiomeThemeOverride;
    using namespace ChessHubKitSprite;
    for (int id : {kSnowCampfire, kSanctumAltar})
        CHECK(BattleAtmosphere::fixtureLight({BiomeKitPack::ChessHubs, id}) == StageLight::Hearth);
    CHECK(BattleAtmosphere::fixtureLight({BiomeKitPack::PalaceEstate, PalaceKitSprite::kChest}) == StageLight::None);
    CHECK(BattleAtmosphere::fixtureLight({BiomeKitPack::MountainSect, SectKitSprite::kBronzeCauldron}) == StageLight::None);
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    plan.at(30, 30).foregroundPrimary = {BiomeKitPack::PalaceEstate, PalaceKitSprite::kFloorLamp};
    std::vector<BattleCastShadow> shadows;
    std::vector<BattleGroundQuad> pools, shafts;
    for (auto theme : {None, SpringBamboo, JiangnanRiverside, PeachValley, SongshanAutumn,
        StarTerrace, SnowPeak, PalaceFinale, SanctumGauntlet})
        for (auto layout : {BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D})
        {
            const auto profile = BattleAtmosphere::profileForBattlefield(ChessBattlefieldDefinition{.id = 23}, theme, false);
            BattleAtmosphere::buildCastShadows(plan, profile, {32, 32}, 8, 8, shadows, {}, 0, layout);
            BattleAtmosphere::buildStageLights(shadows, profile, 4, pools, shafts);
            REQUIRE(pools.size() == 1);
            CHECK(shafts.empty());
            const auto& q = pools.front();
            const float y = layout == BattleShadowLayout::Paper25D ? 36.f * 61 : 36.f * 60 - 2 * kClassicTileCenterOffsetPx;
            CHECK(std::abs((q.wx[0] + q.wx[2]) * .5f - 2304.f) < .001f);
            CHECK(std::abs((q.wy90[0] + q.wy90[2]) * .5f - y) < .001f);
        }
}

TEST_CASE("Projection from a hall window needs an unobstructed approach to the carpet", "[chess][atmosphere]")
{
    using namespace PalaceKitSprite;
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    for (int y = 29; y <= 31; ++y)
    {
        auto& wall = plan.at(30, y);
        wall.foregroundPrimary = {BiomeKitPack::PalaceEstate, kIntWallBase + 5};
        wall.paperWallSide = {BiomeKitPack::PalaceEstate, kPaperIntWallSide};
        wall.paperWallHeight = 80;
    }
    plan.at(31, 30).ground = {BiomeKitPack::PalaceEstate, kGroundCarpetBase};
    const auto hall = BattleAtmosphere::profileForBattlefield(23);
    std::vector<BattleCastShadow> shadows;
    std::vector<BattleGroundQuad> pools, shafts;
    for (auto layout : {BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D})
    {
        auto project = [&] {
            BattleAtmosphere::buildCastShadows(plan, hall, {32, 32}, 8, 8, shadows, {}, 0, layout);
            BattleAtmosphere::buildStageLights(shadows, hall, 0, pools, shafts);
            CHECK(pools.empty());
        };
        project();
        REQUIRE(shafts.size() == 1);
        CHECK(shafts[0].topZ == 0);
        plan.at(30, 30).paperWallSide.spriteId = kPaperIntDoorSide;
        project();
        CHECK(shafts.empty());
        plan.at(30, 30).paperWallSide.spriteId = kPaperIntWallSide;
        plan.at(31, 30).paperWallHeight = 80;
        project();
        CHECK(shafts.empty());
        plan.at(31, 30).paperWallHeight = 0;
    }
}

TEST_CASE("Paper clouds clip to both the horizon and the viewport", "[chess][atmosphere]")
{
    CHECK(PaperSky::cloudVisibleHeight(80, 70, 104.5f, 720) == 24.5f);
    CHECK(PaperSky::cloudVisibleHeight(110, 70, 104.5f, 720) == 0);
    CHECK(PaperSky::cloudVisibleHeight(-30, 80, 104.5f, 720) == 50);
    CHECK(PaperSky::cloudVisibleHeight(700, 80, 810, 720) == 20);
}

TEST_CASE("Paifang with no Paper extrusion casts a full tall-wall shadow", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    const BattleAtmosphereProfile profile;
    const auto ray = profile.sun.gridShadow(96);
    for (int id : {PalaceKitSprite::kPaifangFront, PalaceKitSprite::kPaifangBack})
    {
        plan.at(30, 30).foregroundPrimary = {BiomeKitPack::PalaceEstate, id};
        std::vector<BattleCastShadow> shadows;
        BattleAtmosphere::buildCastShadows(plan, profile, {30, 30}, 8, 8, shadows, {}, 0, BattleShadowLayout::Paper25D);
        REQUIRE(std::ranges::any_of(shadows, [&](const auto& shadow) {
            return !shadow.uniformBaseAlpha && shadow.castDx == ray.x && shadow.castDy == ray.y;
        }));
    }
}

TEST_CASE("Paper horizon matches camera projection at shallow and steep pitches", "[chess][atmosphere]")
{
    for (float fov : {40.f, 75.f})
        for (float elevation : {0.f, 20.f, 120.f})
        {
            const Pointf eye{100, 0, elevation};
            const Camera camera(eye, {}, 1280, 720, fov, 1);
            const auto vanishing = camera.project(eye + Pointf{-100000, 0, 0});
            CHECK(std::abs(camera.horizonY() - vanishing.y) < .001f);
            if (elevation == 120) CHECK(camera.horizonY() < 0);
        }
}

TEST_CASE("Paper wall faces follow sun azimuth and low sun warms lit faces", "[chess][atmosphere]")
{
    const auto corners = BattleSceneRenderMath::paperCaveCellCorners(10, 20, 64, 36.0f);
    auto tint = [&](int edge, float azimuth, float elevation) {
        return BattleSceneRenderMath::paperWallFaceTint(corners[edge], corners[(edge + 1) % 4],
            BattleSunLight(azimuth, elevation).direction());
    };
    for (int edge = 0; edge < 4; ++edge)
    {
        const float outward = -45.0f + edge * 90.0f;
        const auto lit = tint(edge, outward, 25);
        const auto shade = tint((edge + 2) % 4, outward, 25);
        const auto flipped = tint(edge, outward + 180, 25);
        const auto high = tint(edge, outward, 60);
        CHECK(lit.r > shade.r);
        CHECK(lit.g > shade.g);
        CHECK(lit.r > lit.b);
        CHECK(shade.b > shade.r);
        CHECK(lit.r - lit.b > high.r - high.b);
        CHECK(flipped.r == shade.r);
        CHECK(flipped.g == shade.g);
        CHECK(flipped.b == shade.b);
    }
}

static bool quadIntersectsRectInterior(const BattleCastShadow& s, float rx0, float ry0, float rx1, float ry1) {
    const std::array<SDL_FPoint, 4> q{
        SDL_FPoint{ s.edgeX0, s.edgeY0 },
        SDL_FPoint{ s.edgeX0 + s.castDx * s.tipScale0, s.edgeY0 + s.castDy * s.tipScale0 },
        SDL_FPoint{ s.edgeX1 + s.castDx * s.tipScale1, s.edgeY1 + s.castDy * s.tipScale1 },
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
}

TEST_CASE("BattleAtmosphere selects biome-appropriate lighting and weather profiles", "[chess][atmosphere]")
{
    const auto snow = BattleAtmosphere::profileForBattlefield(0);
    CHECK(snow.preset == BattleAtmospherePreset::SnowMountain);
    CHECK(snow.weather == BattleWeatherKind::SnowFlurries);
    CHECK(snow.particleCount == 52);
    CHECK_FALSE(snow.indoorFill.has_value());

    const auto cave = BattleAtmosphere::profileForBattlefield(16);
    CHECK(cave.preset == BattleAtmospherePreset::TreasureCavern);
    CHECK(cave.weather == BattleWeatherKind::CavernDust);
    CHECK(cave.indoorFill.has_value());

    const auto emei = BattleAtmosphere::profileForBattlefield(20);
    CHECK(emei.preset == BattleAtmospherePreset::TempleHall);
    CHECK(emei.weather == BattleWeatherKind::TempleIncense);
    CHECK(emei.indoorFill.has_value());

    const auto forest = BattleAtmosphere::profileForBattlefield(24);
    CHECK(forest.preset == BattleAtmospherePreset::ForestBreeze);
    CHECK(forest.weather == BattleWeatherKind::ForestLeaves);
    CHECK_FALSE(forest.indoorFill.has_value());

    const auto shaolin = BattleAtmosphere::profileForBattlefield(8);
    CHECK(shaolin.preset == BattleAtmospherePreset::SunlitCourtyard);
    CHECK(shaolin.weather == BattleWeatherKind::TempleIncense);
    CHECK_FALSE(shaolin.indoorFill.has_value());

    const auto kongtong = BattleAtmosphere::profileForBattlefield(5);
    CHECK(kongtong.preset == BattleAtmospherePreset::MistyMountainRain);
    CHECK(kongtong.weather == BattleWeatherKind::MountainMistRain);
    CHECK(kongtong.particleCount == 44);
    CHECK_FALSE(kongtong.indoorFill.has_value());

    const auto taishan = BattleAtmosphere::profileForBattlefield(10);
    CHECK(taishan.preset == BattleAtmospherePreset::SunsetRidge);
    CHECK(taishan.weather == BattleWeatherKind::ForestLeaves);

    const auto leigu = BattleAtmosphere::profileForSubMap(53);
    CHECK(leigu.preset == BattleAtmospherePreset::BambooHermitage);
    CHECK(leigu.weather == BattleWeatherKind::ForestLeaves);
    CHECK_FALSE(leigu.indoorFill.has_value());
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

    // Each connected Classic post contributes to the outside silhouette or the central recess.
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
    CHECK(castStripCount >= 8);
    CHECK(tuckStripCount == 8);
    CHECK(radialCount == 2);

    std::vector<BattleGroundQuad> quads;
    BattleAtmosphere::buildCastShadowQuads(shadows, profile, quads);
    REQUIRE(quads.size() == shadows.size());

    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    BattleAtmosphere::appendClassicGroundQuads(quads, 0.0f, 0.0f, 0.0f, 0.0f, 4000.0f, 4000.0f, verts, indices);
    CHECK(verts.size() == quads.size() * 4);
    CHECK(indices.size() == quads.size() * 6);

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
    CHECK(verts.size() == quads.size() * 4);
    CHECK(indices.size() == quads.size() * 6);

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
        auto fenceProfile = BattleAtmosphere::profileForBattlefield(4);
        fenceProfile.sun = { 166.0f, 50.0f };
        BattleAtmosphere::buildCastShadows(
            *fencePlan, fenceProfile, Point{ 20, 21 }, 6, 6,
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

TEST_CASE("Paper ground subdivision shares grid samples and culls before tessellation", "[chess][atmosphere]")
{
    const BattleGroundQuad quad{
        .wx = {0, 64, 64, 0}, .wy90 = {0, 0, 64, 64},
        .u = {0, 1, 1, 0}, .v = {0, 0, 1, 1}, .color = {1, 1, 1, 1}
    };
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    int depthCalls{};
    auto draw = [&](float offset) {
        BattleAtmosphere::appendPaperGroundQuads(
            std::span(&quad, 1), 0, 8, 128, 128,
            [&](Pointf) { ++depthCalls; return 200.f; },
            [&](Pointf p) { return Pointf{p.x + offset, p.y, 200}; },
            vertices, indices, 4);
    };
    draw(-100);
    CHECK(vertices.empty());
    CHECK(indices.empty());
    CHECK(depthCalls == 4);
    depthCalls = 0;
    draw(0);
    REQUIRE(vertices.size() == 64);
    REQUIRE(indices.size() == 96);
    CHECK(depthCalls <= 4 + 25);
    for (int cell = 0; cell < 16; ++cell)
    {
        const int x = cell % 4, y = cell / 4;
        constexpr int dx[]{0, 1, 1, 0}, dy[]{0, 0, 1, 1};
        for (int k = 0; k < 4; ++k)
        {
            const auto& v = vertices[cell * 4 + k];
            CHECK(v.position.x == (x + dx[k]) * 16);
            CHECK(v.position.y == (y + dy[k]) * 16);
            CHECK(v.tex_coord.x == v.position.x / 64);
            CHECK(v.tex_coord.y == v.position.y / 64);
        }
    }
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

    // Crop the landing at the map edge without stretching the remaining light.
    // A crown projecting entirely off the terrain cannot leave an orphan shaft.
    const std::array lights{
        BattleCastShadow{.gridX = 63.85f, .gridY = 63.5f, .canopy = true, .light = StageLight::Canopy},
        BattleCastShadow{.gridX = 72, .gridY = 72, .canopy = true, .light = StageLight::Canopy},
    };
    std::vector<BattleGroundQuad> shafts;
    BattleAtmosphere::buildStageLights(lights, BattleAtmosphere::profileForBattlefield(24), 12.3, quads, shafts);
    REQUIRE(quads.size() == 1);
    REQUIRE(shafts.size() == 1);
    assertInsideDiamond(quads.front());
    CHECK(quads.front().u[2] < .4f);
    CHECK(quads.front().v[2] < .8f);

    // Light the exposed back walls, never the foreground or the center of a chamber.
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
    quads.clear();
    shafts.clear();
    BattleAtmosphere::appendSceneLights(*cavePlan, BattleShadowLayout::Paper25D,
        BattleAtmosphere::profileForBattlefield(cave), 1.5, quads, shafts);
    CHECK(shafts.empty());
    REQUIRE(cavePlan->mountedLights.size() == 2);
    REQUIRE(quads.size() == cavePlan->mountedLights.size());
    for (size_t i = 0; i < quads.size(); ++i)
    {
        const auto& [p, spill] = cavePlan->mountedLights[i];
        CHECK(spill.x + spill.y == 1);
        CHECK(cavePlan->at(p.x, p.y).occupied);
        CHECK_FALSE(cavePlan->at(p.x + spill.x, p.y + spill.y).occupied);
        const auto& q = quads[i];
        assertInsideDiamond(q);
        for (int k = 0; k < 4; ++k)
        {
            const float x = (q.wx[k] + q.wy90[k]) / 72.f - 32;
            const float y = (q.wy90[k] - q.wx[k]) / 72.f + 32;
            CHECK((x - p.x) * spill.x + (y - p.y) * spill.y >= .499f);
        }
    }
}

TEST_CASE("Receiver shade follows clipped elevated walls and canopies without self-darkening", "[chess][atmosphere]")
{
    const BattleAtmosphereProfile profile;
    auto world = [](float x, float y, float z = 0.f) { return Pointf{36 * (64 + x - y), 36 * (x + y), z}; };
    const BattleCastShadow wall{.shape = BattleShadowShape::WallStrip, .edgeX0 = 10, .edgeY0 = 10,
        .edgeX1 = 12, .edgeY1 = 10, .castDy = 4, .elevationPx = 36, .alpha = profile.tallWallShadowAlpha,
        .tipScale0 = 0.25f, .tipScale1 = 1.0f};
    const BattleCastShadow tree{.gridX = 20, .gridY = 20, .halfGridX = 1, .halfGridY = 1,
        .alpha = profile.treeShadowAlpha, .canopy = true};
    const BattleCastShadow prop{.gridX = 30, .gridY = 30, .halfGridX = 1, .halfGridY = 1, .alpha = profile.propShadowAlpha};
    BattleShadeField field;
    field.rebuild(std::array{wall, wall, tree, tree, prop}, profile);
    CHECK(field.sample(world(10, 9)) == 1);
    CHECK(field.sample(world(9.25f, 11)) == 0);
    const float inside = field.sample(world(10.75f, 11));
    CHECK(inside > 0.5f);
    CHECK(inside < 0.75f);
    CHECK(field.sample(world(10.75f, 11, 48)) == inside * 0.5f);
    CHECK(field.sample(world(10.75f, 11, 96)) == 0);
    const float canopy = field.sample(world(20, 20));
    CHECK(canopy > 0.4f);
    CHECK(canopy < 0.7f);
    CHECK(field.sample(world(20.875f, 20)) > 0);
    CHECK(field.sample(world(20.875f, 20)) < canopy);
    CHECK(field.sample(world(30, 30)) == 0);
    field.rebuild({}, profile);
    CHECK(field.sample(world(10, 9)) == 0);
    const auto tint = BattleAtmosphere::computeDynamicShadowTint(profile, 1);
    const auto shaded = BattleAtmosphere::applySpriteLight({255, 255, 255, 92}, {1, 1, 1, 1}, 1, tint);
    CHECK(shaded.r >= 198);
    CHECK(shaded.r < 218);
    CHECK(shaded.r < shaded.g);
    CHECK(shaded.g < shaded.b);
    CHECK(shaded.a == 92);
}

TEST_CASE("Cloud projection agrees at world anchors, tile seams and the transparent horizon", "[chess][atmosphere]")
{
    const BattleAtmosphereProfile profile;
    const auto layer = BattleAtmosphere::ambientLayer(profile, 13.25, 0.75f);
    const auto rgba = BattleAtmosphere::generateCloudShadowRgba(profile);
    const Pointf p{layer.scroll.x, 2 * layer.scroll.y};
    const auto a = layer.sample(rgba, p);
    const auto b = layer.sample(rgba, p + Pointf{BattleAmbientLayer::width, -2 * BattleAmbientLayer::height});
    CHECK(a.r == b.r);
    CHECK(a.g == b.g);
    CHECK(a.b == b.b);
    CHECK(a.r < 1);
    CHECK(layer.sample(rgba, p, 0).r == 1);
    CHECK(layer.sample({}, p).r == 1);
    const auto color = BattleAtmosphere::applySpriteLight({220, 100, 50, 72}, a, 0, {});
    CHECK(color.r == std::lround(220 * a.r));
    CHECK(color.a == 72);
    const auto sanctum = BattleAtmosphere::profileForSubMap(53, BiomeThemeOverride::SanctumGauntlet, true);
    CHECK_FALSE(sanctum.enableDynamicWeatherCycle);
    CHECK(sanctum.indoorFill.has_value());
    ChessBattlefieldDefinition cave;
    cave.biomeArchetype = ChessBattlefieldBiomeArchetype::MountainCave;
    const auto winter = BattleAtmosphere::profileForBattlefield(cave, BiomeThemeOverride::SnowPeak, true);
    CHECK(winter.preset == BattleAtmospherePreset::TreasureCavern);
    CHECK(winter.weather == BattleWeatherKind::CavernDust);
}

TEST_CASE("Paper rails cast from the face center and shore props use the prop weight", "[chess][atmosphere]")
{
    BattleAtmosphereProfile profile;
    BiomeKitScenePlan plan;
    plan.cells.resize(BiomeKitScenePlan::kCellCount);
    auto& cell = plan.at(16, 18);
    cell.foregroundPrimary = {BiomeKitPack::MountainSect, SectKitSprite::kWoodFenceBase + 10};
    cell.paperRail = {BiomeKitPack::Riverside, RiversideKitSprite::kPaperRailBase + 10};
    std::vector<BattleCastShadow> shadows;
    BattleAtmosphere::buildCastShadows(plan, profile, {16, 18}, 4, 4, shadows, {}, 0, BattleShadowLayout::Paper25D);
    REQUIRE(shadows.size() == 1);
    const auto& s = shadows.front();
    CHECK(s.edgeX0 == 15.5f);
    CHECK(s.edgeX1 == 16.5f);
    CHECK(s.edgeY0 == 18);
    CHECK(s.edgeY1 == 18);
    CHECK(s.castDx == profile.sun.gridShadow(52).x);
    CHECK(s.alpha == profile.lowWallShadowAlpha);
    std::vector<BattleGroundQuad> mask;
    BattleAtmosphere::buildCastShadowQuads(shadows, profile, mask, 0.5f, true, true);
    REQUIRE(mask.size() == 1);
    CHECK(mask.front().color.a == float(profile.lowWallShadowAlpha) / profile.tallWallShadowAlpha);
    for (int i = 0; i < 4; ++i)
        CHECK(BattleAtmosphere::silhouetteOpacity({BiomeKitPack::Riverside, RiversideKitSprite::kShorePropBase + i}, profile)
            == float(profile.propShadowAlpha) / profile.tallWallShadowAlpha);
    CHECK(BattleAtmosphere::silhouetteOpacity(cell.paperRail, profile) == 0);
}

TEST_CASE("Classic fighter pivots ignore changing foot hulls, unlike sloped scenery", "[chess][atmosphere]")
{
    for (float offset : {3.5f, -33.f})
    {
        SpriteShadowFootprint fp{{0, 10, 84, 87}, 40 + offset, 82, 0.5f, true};
        const auto actor = BattleAtmosphere::makeClassicSilhouetteCaster(nullptr, {0, 0, 90, 110},
            90, 110, 40, 106, 200, 300, 1, 1, fp, 11, 0.16f, true);
        CHECK(actor.footX == 200);
        CHECK(actor.footY == 291);
        CHECK(actor.groundSlope == 0);
    }
}

TEST_CASE("Paper cast gradients survive near plane clipping", "[chess][atmosphere]")
{
    const BattleGroundQuad q{.wx = {10, 50, 50, 10}, .wy90 = {0, 0, 40, 40}, .v = {0, 0, 1, 1},
        .color = {0, 0, 0, 0.8f}, .topAlphaScale = 0.55f};
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    BattleAtmosphere::appendPaperGroundQuads(std::span(&q, 1), 0, 20, 100, 100,
        [](Pointf p) { return p.y; }, [](Pointf p) { return p; }, vertices, indices, 1);
    REQUIRE(vertices.size() == 4);
    for (const auto& v : vertices)
        CHECK(std::abs(v.color.a - std::lerp(0.44f, 0.8f, v.tex_coord.y)) < 1e-5f);
}

TEST_CASE("Contact follows the Paper stance and canopy shade moves out in low sunlight", "[chess][atmosphere]")
{
    BattlePaperSilhouetteCaster caster{.anchor = {100, 200, 0}, .paperRight = {0, 1, 0}, .contactRadius = 15, .contactOpacity = 0.22f};
    const auto contact = BattleAtmosphere::paperContactShadow(caster);
    CHECK(contact.wy90[0] < 184);
    CHECK(contact.wy90[1] > 216);
    CHECK(std::abs(contact.wx[0] - 100) < 12);
    CHECK(contact.color.a == 0.22f);
    BiomeKitScenePlan plan;
    plan.cells.resize(BiomeKitScenePlan::kCellCount);
    plan.at(32, 32).foregroundPrimary = {BiomeKitPack::SharedNature, NatureKitSprite::kTreePine};
    BattleAtmosphereProfile profile;
    profile.sun = {225, 27};
    std::vector<BattleCastShadow> shadows;
    BattleAtmosphere::buildCastShadows(plan, profile, {32, 32}, 5, 5, shadows, {}, 0, BattleShadowLayout::Paper25D);
    REQUIRE(shadows.size() == 1);
    BattleShadeField field;
    field.rebuild(shadows, profile);
    const auto ray = profile.sun.worldShadowPerZ();
    const Pointf root{2304, 2304};
    CHECK(field.sample(root) < 0.05f);
    CHECK(field.sample(root + Pointf{ray.x, ray.y} * 140.f) > 0.5f);
}

TEST_CASE("Cloud shadows skip empty clipped ground regions", "[chess][atmosphere]")
{
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    for (const float extent : {0.f, -1.f})
    {
        BattleAtmosphere::appendAmbientGeometry({}, extent, 720, 100, 50, vertices, indices);
        BattleAtmosphere::appendAmbientGeometry({}, 1280, extent, 100, 50, vertices, indices);
    }
    CHECK(vertices.empty());
    CHECK(indices.empty());
}

TEST_CASE("BattleAtmosphere wraps each effect continuously past 10 hours with no clock-reset jump", "[chess][atmosphere]")
{
    const auto profile = BattleAtmosphere::profileForBattlefield(24);

    // Cloud shadow phase must advance at the configured speed across the ten-hour boundary.
    std::vector<SDL_Vertex> vA, vB;
    std::vector<int> iA, iB;
    const auto layerA = BattleAtmosphere::ambientLayer(profile, 35999.9, 0.5f);
    const auto layerB = BattleAtmosphere::ambientLayer(profile, 36000.1, 0.5f);
    BattleAtmosphere::appendAmbientGeometry(layerA, 1280.0f, 720.0f, 100.0f, 50.0f, vA, iA);
    BattleAtmosphere::appendAmbientGeometry(layerB, 1280.0f, 720.0f, 100.0f, 50.0f, vB, iB);
    REQUIRE_FALSE(vA.empty());
    REQUIRE_FALSE(vB.empty());
    const float cloudDeltaX = (vA[0].tex_coord.x - vB[0].tex_coord.x) * BattleAmbientLayer::width;
    const float wrappedCloudDelta = std::remainder(cloudDeltaX, BattleAmbientLayer::width);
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

    // Light can breathe at the ten-hour boundary, but canopy rays and their
    // landings stay anchored in the world instead of drifting across the screen.
    const std::array lights{BattleCastShadow{.gridX = 32, .gridY = 32, .canopy = true, .light = StageLight::Canopy}};
    std::vector<BattleGroundQuad> poolsA, poolsB, shaftsA, shaftsB;
    BattleAtmosphere::buildStageLights(lights, profile, 35999.9, poolsA, shaftsA);
    BattleAtmosphere::buildStageLights(lights, profile, 36000.1, poolsB, shaftsB);
    auto checkStable = [](const auto& before, const auto& after) {
        REQUIRE(before.size() == 1);
        REQUIRE(after.size() == 1);
        CHECK(before.front().wx == after.front().wx);
        CHECK(before.front().wy90 == after.front().wy90);
        CHECK(before.front().color.a > 0);
        CHECK(std::abs(before.front().color.a - after.front().color.a) < .01f);
    };
    checkStable(poolsA, poolsB);
    checkStable(shaftsA, shaftsB);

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
        == static_cast<std::size_t>(BattleAtmosphere::kAmbientTextureSize * BattleAtmosphere::kAmbientTextureSize * 4));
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

    auto lowSun = sunnyProfile;
    lowSun.sun = { 180, 20 };
    const auto lowTint = BattleAtmosphere::computeDynamicShadowTint(lowSun, 1.0f);
    CHECK(lowTint.r > clearTint.r);
    CHECK(lowTint.b < clearTint.b);

    // 2. Silhouette caster classification includes all 7 bamboo variants, waving banners, cauldrons, dummy, and furniture;
    // excludes walls, fences, and flat ground clutter.
    auto casts = [&](BiomeKitSpriteRef ref) { return BattleAtmosphere::silhouetteOpacity(ref, sunnyProfile) > 0; };
    CHECK(casts({ BiomeKitPack::SharedNature, NatureKitSprite::kTreeBamboo }));
    for (int id = NatureKitSprite::kTreeBambooArch; id <= NatureKitSprite::kTreeBambooBushFlip; ++id)
    {
        CHECK(casts({ BiomeKitPack::SharedNature, id }));
    }
    CHECK(casts({ BiomeKitPack::MountainSect, SectKitSprite::kWarBanner }));
    CHECK(casts({ BiomeKitPack::MountainSect, SectKitSprite::kWarBannerFlip }));
    CHECK(casts({ BiomeKitPack::MountainSect, SectKitSprite::kTrainingDummy }));
    CHECK(casts({ BiomeKitPack::MountainSect, SectKitSprite::kBronzeCauldron }));
    CHECK(casts({ BiomeKitPack::MountainSect, SectKitSprite::kStoneGoTable }));
    CHECK_FALSE(casts({ BiomeKitPack::MountainSect, SectKitSprite::kBambooWallBase + 5 }));
    CHECK_FALSE(casts({ BiomeKitPack::SharedNature, NatureKitSprite::kGroundGrassBase }));
    CHECK_FALSE(casts({ BiomeKitPack::MountainSect, SectKitSprite::kMeditationCushion }));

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
        const BattleSunLight sun{ 135, 45 };

        std::vector<SDL_Vertex> verts;
        std::vector<int> indices;
        BattleAtmosphere::appendClassicSilhouetteQuad(sun, caster, false, 512.0f, 512.0f, 1280.0f, 720.0f, verts, indices);
        REQUIRE(verts.size() == 4);
        REQUIRE(indices.size() == 6);
        // Bottom-left / bottom-right (y == footY, h == 0) stay locked directly on footY with zero detachment.
        CHECK(std::abs(verts[3].position.x - 368.0f) < 1e-3f);
        CHECK(std::abs(verts[3].position.y - 300.0f) < 1e-3f);
        CHECK(std::abs(verts[2].position.x - 432.0f) < 1e-3f);
        CHECK(std::abs(verts[2].position.y - 300.0f) < 1e-3f);
        // The top-left corner projects 128 units of height along the active sun.
        CHECK(std::abs(verts[0].position.x - (368.0f + 128.0f * sun.classicShadowPerZ().x)) < 1e-3f);
        CHECK(std::abs(verts[0].position.y - (300.0f + 128.0f * sun.classicShadowPerZ().y)) < 1e-3f);
        // Atlas UVs are normalized by texture dimensions and carry pure black coverage alpha.
        CHECK(std::abs(verts[0].tex_coord.x - 64.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[0].tex_coord.y - 128.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[2].tex_coord.x - 192.0f / 512.0f) < 1e-4f);
        CHECK(std::abs(verts[2].tex_coord.y - 384.0f / 512.0f) < 1e-4f);
        CHECK(verts[0].color.r == 0.0f);
        CHECK(verts[0].color.g == 0.0f);
        CHECK(verts[0].color.b == 0.0f);
        CHECK(std::abs(verts[0].color.a - 0.8f * 0.55f) < 1e-4f);
        CHECK(std::abs(verts[2].color.a - 0.8f) < 1e-4f);

        // Offscreen caster is culled cleanly.
        caster.footX = -500.0f;
        verts.clear();
        indices.clear();
        BattleAtmosphere::appendClassicSilhouetteQuad(sun, caster, false, 512.0f, 512.0f, 1280.0f, 720.0f, verts, indices);
        CHECK(verts.empty());
        CHECK(indices.empty());
    }

    // 4. Paper 2.5D silhouette quad projects billboard onto terrain plane along the same world-space ray.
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
        REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad(sunnyProfile.sun, caster, false, 200.0f, 400.0f, quad));
        CHECK(std::abs(quad.wx[0] - (975.0f + 100.0f * sunnyProfile.sun.worldShadowPerZ().x)) < 1e-3f);
        CHECK(std::abs(quad.wy90[0] - (800.0f + 100.0f * sunnyProfile.sun.worldShadowPerZ().y)) < 1e-3f);
        CHECK(std::abs(quad.wx[3] - 975.0f) < 1e-3f);
        CHECK(std::abs(quad.wy90[3] - 800.0f) < 1e-3f);
        const auto grounded = quad;
        CHECK(grounded.topAlphaScale == 0.55f);
        caster.anchor.z = 32;
        REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad(sunnyProfile.sun, caster, false, 200, 400, quad));
        for (int i = 0; i < 4; ++i)
        {
            CHECK(std::abs(quad.wx[i] - grounded.wx[i] - 32 * sunnyProfile.sun.worldShadowPerZ().x) < .001f);
            CHECK(std::abs(quad.wy90[i] - grounded.wy90[i] - 32 * sunnyProfile.sun.worldShadowPerZ().y) < .001f);
        }
        CHECK(std::abs(quad.u[1] - 0.5f) < 1e-4f);
        CHECK(std::abs(quad.v[2] - 0.5f) < 1e-4f);
    }

    // 5. Wall-to-wall blocking clips shadow rays before they bleed through a perpendicular partition,
    // and wallStripsOnly + maskMode omits RadialEllipse blobs while retaining relative wall strength.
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
        auto profile = BattleAtmosphere::profileForBattlefield(8);
        profile.sun = { 161.56505f, 53.675575f };
        std::vector<BattleCastShadow> shadows;
        BattleAtmosphere::buildCastShadows(*plan, profile, Point{ 21, 20 }, 8, 8, shadows);
        // True 2D convex-polygon (SAT) interior overlap test between a WallStrip quad and blocker rect [rx0,rx1]x[ry0,ry1].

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
                if (s.uniformBaseAlpha && std::abs(s.edgeX0 - 20.0f) < 0.05f && std::abs(s.edgeY0 - 23.5f) < 0.05f && std::abs(s.edgeY1 - 23.78f) < 0.05f)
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
        std::size_t index = 0;
        for (const auto& strip : shadows)
        {
            if (strip.shape != BattleShadowShape::WallStrip) continue;
            const auto& q = maskQuads[index++];
            CHECK(q.color.r == 0.0f);
            CHECK(q.color.g == 0.0f);
            CHECK(q.color.b == 0.0f);
            CHECK(std::abs(q.color.a - float(strip.alpha) / profile.tallWallShadowAlpha) < 1e-4f);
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

        auto paperWallProfile = BattleAtmosphere::profileForBattlefield(8);
        paperWallProfile.sun = { 161.56505f, 53.675575f };

        // 6a. Unobstructed run (20,20) + (21,20) emits 1 full unclipped strip for (20,20)'s north face.
        {
            const auto bfOpen = makePaperWallBf({ { 20, 20 }, { 21, 20 } });
            const auto planOpen = resolveBattlefieldBiomeKit(bfOpen);
            REQUIRE(planOpen.has_value());
            std::vector<BattleCastShadow> shadowsOpen;
            BattleAtmosphere::buildCastShadows(
                *planOpen, paperWallProfile, Point{ 20, 20 }, 6, 6,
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
            const auto ray = paperWallProfile.sun.gridShadow(planOpen->at(20, 20).paperWallHeight);
            CHECK(std::abs(north20->castDx - ray.x) < 1e-4f);
            CHECK(std::abs(north20->castDy - ray.y) < 1e-4f);
        }

        // True 2D SAT intersection test verifying the ENTIRE emitted quad stays disjoint from blocker [bx, bx+1] x [by, by+1].
        auto assertQuadOutsidePaperBlocker = [](const BattleCastShadow& s, float bx, float by) {
            const std::array<SDL_FPoint, 4> q{
                SDL_FPoint{ s.edgeX0, s.edgeY0 },
                SDL_FPoint{ s.edgeX0 + s.castDx * s.tipScale0, s.edgeY0 + s.castDy * s.tipScale0 },
                SDL_FPoint{ s.edgeX1 + s.castDx * s.tipScale1, s.edgeY1 + s.castDy * s.tipScale1 },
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
                *planCorner, paperWallProfile, Point{ 20, 20 }, 6, 6,
                shadowsCorner, {}, 0, BattleShadowLayout::Paper25D);
            const auto fullRay = paperWallProfile.sun.gridShadow(planCorner->at(20, 20).paperWallHeight);
            bool leftFullLength = false;
            bool rightClippedBeforeBlocker = false;
            for (const auto& s : shadowsCorner)
            {
                if (s.shape != BattleShadowShape::WallStrip || std::abs(s.edgeY0 - 20.0f) > 1e-4f) continue;
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 21.01f)
                {
                    assertQuadOutsidePaperBlocker(s, 21.0f, 19.0f);
                }
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 20.51f && std::abs(s.castDy - fullRay.y) < 1e-4f)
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
                *planFar, paperWallProfile, Point{ 20, 20 }, 6, 6,
                shadowsFar, {}, 0, BattleShadowLayout::Paper25D);
            const auto fullRay = paperWallProfile.sun.gridShadow(planFar->at(20, 20).paperWallHeight);
            bool leftFullLength = false;
            bool rightClipped = false;
            for (const auto& s : shadowsFar)
            {
                if (s.shape != BattleShadowShape::WallStrip || std::abs(s.edgeY0 - 20.0f) > 1e-4f) continue;
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 21.01f)
                {
                    assertQuadOutsidePaperBlocker(s, 21.0f, 18.0f);
                }
                if (s.edgeX0 >= 19.99f && s.edgeX1 <= 20.26f && std::abs(s.castDy - fullRay.y) < 1e-4f)
                {
                    leftFullLength = true;
                }
                if (s.edgeX0 >= 20.24f && s.edgeX1 <= 21.01f && std::abs(s.castDy) < std::abs(fullRay.y) - 1e-4f)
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
            const auto edgeProfile = paperWallProfile;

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
                const auto ray = edgeProfile.sun.gridShadow(planEdge->at(20, 1).paperWallHeight);
                const float expectedCutU = kStripUBase + (kStripUTip - kStripUBase) / std::abs(ray.y);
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
        CHECK(caveProfile.indoorFill.has_value());
        CHECK(caveProfile.weather == BattleWeatherKind::CavernDust);

        ChessBattlefieldDefinition palaceDef;
        palaceDef.id = 900;
        palaceDef.biomeArchetype = ChessBattlefieldBiomeArchetype::PalaceCourtyard;
        const auto palaceProfile = BattleAtmosphere::profileForBattlefield(palaceDef);
        CHECK(palaceProfile.preset == BattleAtmospherePreset::SunlitCourtyard);
        CHECK_FALSE(palaceProfile.indoorFill.has_value());

        ChessBattlefieldDefinition autoCave;
        autoCave.id = 16;
        autoCave.biomeArchetype = ChessBattlefieldBiomeArchetype::Auto;
        CHECK(BattleAtmosphere::profileForBattlefield(autoCave).preset == BattleAtmospherePreset::TreasureCavern);
    }
}

TEST_CASE("Battle sun projects walls, sprite shadows and rays from one world direction", "[chess][atmosphere]")
{
    CHECK(BattleSunLight(0, -15).elevationDegrees() == 20);
    CHECK(BattleSunLight(0, 90).elevationDegrees() == 75);
    const BiomeKitSpriteRef wall{ BiomeKitPack::MountainSect, SectKitSprite::kWhiteWallBase };
    for (float azimuth : { 0.f, 45.f, 90.f, 135.f, 180.f, 225.f, 270.f, 315.f })
    {
        CAPTURE(azimuth);
        BattleAtmosphereProfile profile;
        profile.sun = { azimuth, 20 };
        const auto light = profile.sun.direction();
        const auto ray = profile.sun.gridShadow(96);
        const int sx = ray.x < 0 ? -1 : 1;
        const int sy = ray.y < 0 ? -1 : 1;
        const auto world = profile.sun.worldShadowPerZ();
        const auto classic = profile.sun.classicShadowPerZ();
        CHECK(std::abs(light.norm() - 1) < 1e-6f);
        CHECK(std::abs(world.x * light.z + light.x) < 1e-6f);
        CHECK(std::abs(world.y * light.z + light.y) < 1e-6f);
        CHECK(std::abs(36 * (ray.x - ray.y) - 96 * classic.x) < 1e-4f);
        CHECK(std::abs(18 * (ray.x + ray.y) - 96 * classic.y) < 1e-4f);
        CHECK(std::abs(36 * (ray.x + ray.y) - 96 * world.y) < 1e-4f);

        for (auto layout : { BattleShadowLayout::ClassicIsometric, BattleShadowLayout::Paper25D })
        {
            BiomeKitScenePlan plan;
            plan.cells.resize(plan.kCellCount);
            plan.at(30, 30).foregroundPrimary = wall;
            plan.at(30, 30).paperWallHeight = 96;
            std::vector<BattleCastShadow> shadows;
            auto build = [&] {
                BattleAtmosphere::buildCastShadows(plan, profile, {30, 30}, 8, 8, shadows, {}, 0, layout);
            };
            build();
            const bool paper = layout == BattleShadowLayout::Paper25D;
            const float center = paper ? 30.5f : 30.f;
            const float hw = paper ? .5f : .22f;
            const float cornerX = center + sx * hw;
            const float cornerY = center + sy * hw;
            int count = 0;
            for (const auto& strip : shadows)
            {
                if (strip.uniformBaseAlpha) continue;
                ++count;
                CHECK(strip.castDx == ray.x);
                CHECK(strip.castDy == ray.y);
                if (strip.edgeX0 == strip.edgeX1)
                {
                    CHECK(strip.edgeX0 == cornerX);
                    CHECK(strip.edgeY0 == cornerY);
                }
                else
                {
                    CHECK(strip.edgeX1 == cornerX);
                    CHECK(strip.edgeY1 == cornerY);
                }
            }
            CHECK(count == (ray.x != 0) + (ray.y != 0));

            const int bx = ray.x == 0 ? 0 : 3 * sx;
            const int by = ray.y == 0 ? 0 : 3 * sy;
            plan.at(30 + bx, 30 + by).foregroundPrimary = wall;
            build();
            int sharedTips = 0;
            SDL_FPoint cornerCast{};
            bool clipped = false;
            for (const auto& strip : shadows)
            {
                if (std::abs(strip.edgeX0 - center) > 1 || std::abs(strip.edgeY0 - center) > 1) continue;
                CHECK_FALSE(quadIntersectsRectInterior(strip, center + bx - hw, center + by - hw,
                    center + bx + hw, center + by + hw));
                if (strip.uniformBaseAlpha) continue;
                clipped |= std::hypot(strip.castDx, strip.castDy) < std::hypot(ray.x, ray.y) - 1e-4f;
                if ((strip.edgeX0 == cornerX && strip.edgeY0 == cornerY)
                    || (strip.edgeX1 == cornerX && strip.edgeY1 == cornerY))
                {
                    if (sharedTips++)
                    {
                        CHECK(strip.castDx == cornerCast.x);
                        CHECK(strip.castDy == cornerCast.y);
                    }
                    cornerCast = { strip.castDx, strip.castDy };
                }
            }
            CHECK(sharedTips == count);
            CHECK(clipped);

            // A connected Classic post exposes both shoulders for an axis-parallel ray.
            if (!paper && (ray.x == 0 || ray.y == 0))
            {
                plan.at(30 + bx, 30 + by).foregroundPrimary = {};
                plan.at(30 + (ray.x == 0 ? 0 : sx), 30 + (ray.y == 0 ? 0 : sy)).foregroundPrimary = wall;
                for (int side : { -1, 1 })
                    plan.at(30 + (ray.x == 0 ? side : 0), 30 + (ray.y == 0 ? side : 0)).foregroundPrimary = wall;
                build();
                int shoulders = 0;
                for (const auto& strip : shadows)
                {
                    if (strip.uniformBaseAlpha) continue;
                    const bool origin = ray.x == 0
                        ? strip.edgeY0 == cornerY && std::abs((strip.edgeX0 + strip.edgeX1) / 2 - center) < .49f
                        : strip.edgeX0 == cornerX && std::abs((strip.edgeY0 + strip.edgeY1) / 2 - center) < .49f;
                    if (origin) ++shoulders;
                }
                CHECK(shoulders == 2);
            }
        }

        const std::array lights{BattleCastShadow{.gridX = 32, .gridY = 32, .canopy = true, .light = StageLight::Canopy}};
        std::vector<BattleGroundQuad> pools, shafts;
        BattleAtmosphere::buildStageLights(lights, profile, 0, pools, shafts);
        REQUIRE(shafts.size() == 1);
        const float height = shafts.front().topZ;
        REQUIRE(height > 0);
        const Pointf landing{64 * 36, 64 * 36, 0};
        const Pointf crown = landing + light * (height / light.z);

        std::vector<SDL_Vertex> vertices;
        std::vector<int> indices;
        BattleAtmosphere::appendClassicGroundQuads(shafts, landing.x, landing.y * .5f, 400, 300, 800, 600, vertices, indices);
        REQUIRE(vertices.size() == 4);
        const auto& a = vertices[0].position;
        const auto& b = vertices[1].position;
        CHECK(std::abs((a.x + b.x) * .5f - (400 - height * classic.x)) < .002f);
        CHECK(std::abs((a.y + b.y) * .5f - (300 - height * (1 + classic.y))) < .002f);

        // Perspective projection is not affine: compare the actual UV midpoints
        // to the projected crown and landing, not the average of screen corners.
        Camera camera(landing + Pointf{600, -1000, 800}, landing, 800, 600, 60, 1);
        vertices.clear();
        indices.clear();
        BattleAtmosphere::appendPaperGroundQuads(shafts, 0, camera.getNearPlane(), 800, 600,
            [&](Pointf p) { return camera.getDepth(p); }, [&](Pointf p) { return camera.project(p); }, vertices, indices, 2);
        auto checkMidpoint = [&](float v, Pointf worldPoint) {
            const auto mid = std::ranges::find_if(vertices, [v](const auto& vertex) {
                return vertex.tex_coord.x == .5f && vertex.tex_coord.y == v;
            });
            REQUIRE(mid != vertices.end());
            const auto expected = camera.project(worldPoint);
            CHECK(std::abs(mid->position.x - expected.x) < .002f);
            CHECK(std::abs(mid->position.y - expected.y) < .002f);
        };
        checkMidpoint(0, crown);
        checkMidpoint(1, landing);
    }
}

TEST_CASE("Changing the active sun invalidates cached wall shadows", "[chess][atmosphere]")
{
    BattleAtmosphereRenderer renderer;
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    auto update = [&] { return renderer.updateCastShadows(plan, { 20, 20 }, 4, 4); };
    CHECK(update());
    CHECK_FALSE(update());
    renderer.setSunLight({ 45, 20 });
    CHECK(update());
    renderer.setSunLight({ 405, 20 });
    CHECK_FALSE(update());
    renderer.setSunLight({ 44.999f, 20 });
    CHECK(update());
    renderer.setSunLight({ 45, 50 });
    CHECK(update());
}

TEST_CASE("Classic wall shoulders cast across the open recess of a junction", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    const BiomeKitSpriteRef wall{ BiomeKitPack::MountainSect, SectKitSprite::kWhiteWallBase };
    for (int x : { 30, 31 })
        for (int y : { 30, 31 })
            plan.at(x, y).foregroundPrimary = wall;
    for (float azimuth : { 225.f, 225.001f, 210.f, 240.f })
    {
        CAPTURE(azimuth);
        BattleAtmosphereProfile profile;
        profile.sun = { azimuth, 20 };
        std::vector<BattleCastShadow> shadows;
        BattleAtmosphere::buildCastShadows(plan, profile, { 30, 30 }, 4, 4, shadows);
        bool covered = false;
        for (const auto& strip : shadows)
        {
            if (strip.uniformBaseAlpha || strip.edgeX0 != 30.22f || strip.edgeX1 != 30.22f) continue;
            CHECK_FALSE(quadIntersectsRectInterior(strip, 30.78f, 30.22f, 31.22f, 30.78f));
            covered |= quadIntersectsRectInterior(strip, 30.32f, 30.34f, 30.34f, 30.42f);
        }
        CHECK(covered);
    }
}

TEST_CASE("A grazing ray preserves the open Classic junction shoulder", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    const BiomeKitSpriteRef wall{ BiomeKitPack::MountainSect, SectKitSprite::kWhiteWallBase };
    for (Point p : { Point{30, 30}, Point{31, 30}, Point{30, 29} })
        plan.at(p.x, p.y).foregroundPrimary = wall;
    for (float azimuth : { 225.f, 225.001f })
    {
        CAPTURE(azimuth);
        BattleAtmosphereProfile profile;
        profile.sun = { azimuth, 20 };
        std::vector<BattleCastShadow> shadows;
        BattleAtmosphere::buildCastShadows(plan, profile, {30, 30}, 4, 4, shadows);
        float area = 0;
        bool covered = false;
        for (const auto& strip : shadows)
        {
            if (strip.uniformBaseAlpha || strip.edgeX0 != 30.22f || strip.edgeX1 != 30.22f
                || std::min(strip.edgeY0, strip.edgeY1) < 29.5f
                || std::max(strip.edgeY0, strip.edgeY1) > 29.78f) continue;
            CHECK_FALSE(quadIntersectsRectInterior(strip, 29.78f, 29.78f, 30.5f, 30.22f));
            CHECK_FALSE(quadIntersectsRectInterior(strip, 30.5f, 29.78f, 31.22f, 30.22f));
            covered |= quadIntersectsRectInterior(strip, 30.999f, 29.749f, 31.001f, 29.751f);
            area += std::abs((strip.edgeY1 - strip.edgeY0) * strip.castDx)
                * (strip.tipScale0 + strip.tipScale1) * 0.5f;
        }
        CHECK(covered);
        CHECK(std::abs(area - 0.28f * profile.sun.gridShadow(96).x) < 0.001f);
    }
}

TEST_CASE("Classic cave cliffs cast and block at the centered cell boundary", "[chess][atmosphere]")
{
    BiomeKitScenePlan plan;
    plan.cells.resize(plan.kCellCount);
    const BiomeKitSpriteRef cliff{ BiomeKitPack::MountainCave, CaveKitSprite::kCaveCliffBase };
    plan.at(30, 30).foregroundPrimary = plan.at(32, 30).foregroundPrimary = cliff;
    BattleAtmosphereProfile profile;
    profile.sun = { 225, 20 };
    std::vector<BattleCastShadow> shadows;
    BattleAtmosphere::buildCastShadows(plan, profile, { 30, 30 }, 4, 4, shadows);
    REQUIRE(shadows.size() == 2);
    for (const auto& strip : shadows)
    {
        CHECK_FALSE(strip.uniformBaseAlpha);
        CHECK(strip.edgeX0 == strip.edgeX1);
        CHECK(std::abs(strip.edgeY1 - strip.edgeY0) == 1.f);
    }
    CHECK(shadows.front().edgeX0 == 30.5f);
    CHECK(shadows.front().edgeX0 + shadows.front().castDx == 31.5f);
}

TEST_CASE("Nearly parallel silhouettes retain radial mask coverage", "[chess][atmosphere]")
{
    const auto atlas = BattleAtmosphere::generateSoftShadowRgba();
    auto checkFootCoverage = [&](SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint foot,
        SDL_FPoint uvA, SDL_FPoint uvB, SDL_FPoint uvC) {
        const SDL_FPoint across{ b.x - a.x, b.y - a.y }, along{ c.x - a.x, c.y - a.y };
        const SDL_FPoint delta{ foot.x - a.x, foot.y - a.y };
        const float det = across.x * along.y - across.y * along.x;
        const float u = (delta.x * along.y - delta.y * along.x) / det;
        const float v = (across.x * delta.y - across.y * delta.x) / det;
        REQUIRE(u >= 0.f);
        REQUIRE(u < 1.f);
        REQUIRE(v >= 0.f);
        REQUIRE(v < 1.f);
        const int x = static_cast<int>(128 * std::lerp(uvA.x, uvB.x, u));
        const int y = static_cast<int>(64 * std::lerp(uvA.y, uvC.y, v));
        CHECK(atlas.at((y * 128 + x) * 4 + 3) > 127);
    };
    int token{};
    auto* texture = reinterpret_cast<SDL_Texture*>(&token);
    for (float azimuth : { 0.f, 0.01f, 178.8f, 180.f })
    {
        const BattleSunLight sun{ azimuth, 75 };
        BattleSilhouetteCaster caster{ texture, { 32, 32, 40, 80 }, 300, 200, 20, 80, 40, 80, 0.6f };
        std::vector<SDL_Vertex> vertices;
        std::vector<int> indices;
        BattleAtmosphere::appendClassicSilhouetteQuad(sun, caster, true, 256, 256, 800, 600, vertices, indices);
        REQUIRE(indices.size() == 6);
        REQUIRE(vertices.size() == 4);
        CHECK(vertices[0].tex_coord.x == 0.5f / 128);
        CHECK(vertices[1].tex_coord.x == 61.5f / 128);
        CHECK(vertices[0].color.a == caster.opacity);
        CHECK(std::abs(vertices[1].position.y - vertices[0].position.y) > 39);
        // The nearest pixel center samples the opaque central part of the radial atlas.
        const auto a = vertices[0].position, b = vertices[1].position, c = vertices[3].position;
        checkFootCoverage(a, b, c, { caster.footX, caster.footY },
            vertices[0].tex_coord, vertices[1].tex_coord, vertices[3].tex_coord);
        const float px = std::floor((b.x + c.x) * 0.5f) + 0.5f - a.x;
        const float py = std::floor((b.y + c.y) * 0.5f) + 0.5f - a.y;
        const float det = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        const float u = (px * (c.y - a.y) - py * (c.x - a.x)) / det;
        const float v = ((b.x - a.x) * py - (b.y - a.y) * px) / det;
        CHECK(std::abs(u - 0.5f) < 0.1f);
        CHECK(std::abs(v - 0.5f) < 0.1f);
    }
    const BattleSunLight sun{ 215, 50 };
    const auto ray = sun.worldShadowPerZ();
    for (float sign : { 1.f, -1.f })
    {
        const float scale = sign / std::hypot(ray.x, ray.y);
        BattlePaperSilhouetteCaster caster{ texture, { 32, 32, 40, 80 }, { 500, 600, 0 },
            { scale * ray.x, scale * ray.y, 0 }, -20, 20, 80, 0, 0.6f };
        BattleGroundQuad quad;
        REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad(sun, caster, true, 256, 256, quad));
        CHECK(quad.u[0] == 0.5f / 128);
        CHECK(quad.u[1] == 61.5f / 128);
        CHECK(quad.color.a == caster.opacity);
        checkFootCoverage({ quad.wx[0], quad.wy90[0] }, { quad.wx[1], quad.wy90[1] },
            { quad.wx[3], quad.wy90[3] }, { caster.anchor.x, caster.anchor.y },
            { quad.u[0], quad.v[0] }, { quad.u[1], quad.v[1] }, { quad.u[3], quad.v[3] });
        CHECK(std::abs((quad.wx[1]-quad.wx[0])*(quad.wy90[3]-quad.wy90[0])
            - (quad.wy90[1]-quad.wy90[0])*(quad.wx[3]-quad.wx[0])) > 2000);
    }
}

TEST_CASE("Paper billboard rotation fades continuously between mask layers", "[chess][atmosphere]")
{
    const BattleSunLight sun{ 180, 45 };
    int token{};
    BattlePaperSilhouetteCaster caster{ reinterpret_cast<SDL_Texture*>(&token), { 32, 32, 40, 80 },
        {500, 600, 0}, {}, -20, 20, 80, 0, 0.6f };
    float previous = caster.opacity;
    for (int step = 0; step <= 150; ++step)
    {
        const float angle = step * 0.1f * std::numbers::pi_v<float> / 180;
        caster.paperRight = { std::cos(angle), std::sin(angle), 0 };
        auto opacity = [&](bool radial) {
            BattleGroundQuad quad;
            return BattleAtmosphere::buildPaperSilhouetteQuad(sun, caster, radial, 256, 256, quad)
                ? quad.color.a : 0.f;
        };
        const float radial = opacity(true);
        CHECK(std::max(radial, opacity(false)) / caster.opacity == 1.f);
        CHECK(radial <= previous);
        CHECK(previous - radial < 0.015f);
        if (step == 0) CHECK(radial == caster.opacity);
        previous = radial;
    }
    CHECK(previous == 0);
}

TEST_CASE("Padded silhouette feet project onto their ground anchor at low sun", "[chess][atmosphere]")
{
    const Rect bounds{ 4, 2, 32, 68 };
    constexpr float scale = 0.75f;
    const float top = BattleSceneRenderMath::groundedSilhouetteTop(60, scale, bounds);
    CHECK(BattleSceneRenderMath::groundedSilhouetteTop(60, scale, std::nullopt) == 60);
    const BattleSunLight sun{ 90, 25 };
    int token{};
    BattlePaperSilhouetteCaster caster{ reinterpret_cast<SDL_Texture*>(&token), { 0, 0, 40, 80 },
        { 300, 200, 0 }, { 1, 0, 0 }, -15, 15, top, top - 80 * scale, 1 };
    BattleGroundQuad quad;
    REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad(sun, caster, false, 40, 80, quad));
    const float footV = static_cast<float>(bounds.y + bounds.h) / caster.srcRect.h;
    auto foot = [&](const auto& axis) {
        return std::lerp((axis[0] + axis[1]) * 0.5f, (axis[2] + axis[3]) * 0.5f, footV);
    };
    CHECK(std::abs(foot(quad.wx) - caster.anchor.x) < 0.001f);
    CHECK(std::abs(foot(quad.wy90) - caster.anchor.y) < 0.001f);
}

TEST_CASE("Paper props share a solid ground root with their cropped shadows", "[chess][atmosphere]")
{
    const Rect src{64, 128, 80, 128};
    const SpriteShadowFootprint prop{.solidBounds = {8, 6, 64, 92}, .valid = true};
    const auto crop = BattleSceneRenderMath::paperSilhouetteBounds(src, std::nullopt, &prop);
    REQUIRE(crop);
    constexpr float scale = 0.5f;
    const float top = BattleSceneRenderMath::groundedSilhouetteTop(60, scale, crop);
    CHECK(top == 49);
    CHECK(BattleSceneRenderMath::groundedSilhouetteTop(45, scale, crop) == 45);
    const float shadowTop = top - crop->y * scale;
    int token{};
    BattlePaperSilhouetteCaster caster{reinterpret_cast<SDL_Texture*>(&token),
        {src.x + crop->x, src.y + crop->y, crop->w, crop->h}, {300, 200, 0}, {1, 0, 0},
        -16, 16, shadowTop, shadowTop - crop->h * scale};
    caster.clampRootToGround = true;
    BattleGroundQuad quad;
    REQUIRE(BattleAtmosphere::buildPaperSilhouetteQuad({90, 25}, caster, false, 256, 256, quad));
    CHECK((quad.wx[2] + quad.wx[3]) * 0.5f == caster.anchor.x);
    CHECK(quad.wy90[2] == caster.anchor.y);
    CHECK(quad.v[2] == (src.y + 98) / 256.f);

    const auto clipped = BattleSceneRenderMath::paperSilhouetteBounds({64, 128, 60, 90}, std::nullopt, &prop);
    REQUIRE(clipped);
    CHECK(clipped->x + clipped->w == 60);
    CHECK(clipped->y + clipped->h == 90);
}

TEST_CASE("Fallback and mask shadows use the same elevation-dependent color", "[chess][atmosphere]")
{
    BattleAtmosphereProfile profile;
    profile.castShadowColor = { 60, 70, 100, 255 };
    profile.tallWallShadowAlpha = 128;
    BattleCastShadow shadow{ .shape = BattleShadowShape::RadialEllipse, .gridX = 30, .gridY = 30,
        .halfGridX = 1, .halfGridY = 1, .alpha = 128 };
    for (float elevation : { 20.f, 75.f })
    {
        profile.sun = { 0, elevation };
        std::vector<BattleGroundQuad> quads;
        BattleAtmosphere::buildCastShadowQuads(std::span(&shadow, 1), profile, quads);
        REQUIRE(quads.size() == 1);
        const auto color = quads.front().color;
        CHECK(std::lround(color.r * 255) == (elevation == 20 ? 76 : 60));
        CHECK(std::lround(color.b * 255) == (elevation == 20 ? 112 : 122));
        const float strength = 128.f / 255 * 0.78f;
        auto composite = [&](float c) { return std::lround(255 * (1 - strength + strength * c)); };
        const auto tint = BattleAtmosphere::computeDynamicShadowTint(profile, 1);
        CHECK(tint.r == composite(color.r));
        CHECK(tint.g == composite(color.g));
        CHECK(tint.b == composite(color.b));
    }
}

TEST_CASE("All atmosphere presets keep Classic 2D shadow projections well off horizontal", "[chess][atmosphere]")
{
    auto checkSlope = [](const BattleAtmosphereProfile& profile) {
        const auto offset = profile.sun.classicShadowPerZ();
        REQUIRE(std::abs(offset.x) > 0.1f);
        // Classic 2D foreshortens Y by 0.5x; require a rightward low-sun angle (>= 15.5 deg) and full vertical depth (>= 0.25).
        CHECK(std::abs(offset.y) / std::abs(offset.x) >= 0.28f);
        CHECK(std::abs(offset.y) >= 0.25f);
    };
    for (int id : { 0, 4, 5, 8, 10, 16, 20, 23, 24, ChessRiversideMap::BattlefieldId })
    {
        checkSlope(BattleAtmosphere::profileForBattlefield(id));
    }
    for (BiomeThemeOverride theme : {
             BiomeThemeOverride::None,
             BiomeThemeOverride::SpringBamboo,
             BiomeThemeOverride::JiangnanRiverside,
             BiomeThemeOverride::PeachValley,
             BiomeThemeOverride::StarTerrace,
             BiomeThemeOverride::SongshanAutumn,
             BiomeThemeOverride::SnowPeak,
             BiomeThemeOverride::PalaceFinale,
             BiomeThemeOverride::SanctumGauntlet,
         })
    {
        checkSlope(BattleAtmosphere::profileForSubMap(53, theme, false));
        checkSlope(BattleAtmosphere::profileForSubMap(53, theme, true));
    }
}

TEST_CASE("Shadow footprint ignores baked faint shadows and pins diagonal prop legs to ground", "[chess][atmosphere]")
{
    // Build a synthetic 2-legged isometric SE gong-stand sprite (100x120) with baked alpha=50 ground shadow below the legs.
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(100, 120, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface
    };
    REQUIRE(surface != nullptr);
    SDL_FillSurfaceRect(surface.get(), nullptr, 0);
    auto fillAlpha = [&](int x0, int y0, int x1, int y1, Uint8 alpha) {
        auto* pixels = static_cast<Uint8*>(surface->pixels);
        for (int y = y0; y < y1; ++y)
        {
            auto* row = pixels + y * surface->pitch;
            for (int x = x0; x < x1; ++x)
            {
                row[x * 4 + 0] = 200;
                row[x * 4 + 1] = 40;
                row[x * 4 + 2] = 40;
                row[x * 4 + 3] = alpha;
            }
        }
    };
    // Baked translucent ground shadow below both legs (drawn first so solid legs sit on top; must be ignored by footprint).
    fillAlpha(10, 80, 90, 118, 50);
    // Crossbar + left leg ending at y=80 + right leg ending at y=100 (slope = +20 / 40 = +0.50).
    fillAlpha(20, 10, 72, 24, 255);
    fillAlpha(20, 10, 30, 80, 255);
    fillAlpha(60, 20, 70, 100, 255);

    const auto fp = computeSpriteShadowFootprint(*surface);
    REQUIRE(fp.valid);
    CHECK(fp.solidBounds.x == 20);
    CHECK(fp.solidBounds.y == 10);
    CHECK(fp.solidBounds.w == 52);
    CHECK(fp.solidBounds.h == 90);
    CHECK(std::abs(fp.slope - 0.50f) <= 0.08f);

    // Verify both legs sit on the ground baseline (h ~= 0) and clipped intersections interpolate atlas UVs accurately.
    int dummyTex = 0;
    constexpr int kAtlasX = 32;
    constexpr int kAtlasY = 48;
    constexpr float kAtlasW = 256.0f;
    constexpr float kAtlasH = 256.0f;
    const auto caster = BattleAtmosphere::makeClassicSilhouetteCaster(
        reinterpret_cast<SDL_Texture*>(&dummyTex),
        SDL_Rect{ kAtlasX, kAtlasY, 100, 120 },
        100.0f, 120.0f, 50.0f, 100.0f,
        300.0f, 400.0f, 1.0f, 1.0f, fp);
    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    const BattleSunLight sun{ 211.0f, 30.0f };
    BattleAtmosphere::appendClassicSilhouetteQuad(sun, caster, false, kAtlasW, kAtlasH, 1280.0f, 720.0f, verts, indices);
    REQUIRE(verts.size() == 5);
    REQUIRE(indices.size() == 9);

    const float originX = 300.0f - 50.0f;
    const float originY = 400.0f - 100.0f;
    const float leftX = originX + static_cast<float>(fp.solidBounds.x);
    const float rightLegX = originX + 60.0f;
    const float groundAtLeft = caster.footY + caster.groundSlope * (leftX - caster.footX);
    const float groundAtRightLeg = caster.footY + caster.groundSlope * (rightLegX - caster.footX);
    const float expectedLeftLegY = originY + 80.0f;
    const float expectedRightLegY = originY + 100.0f;
    CHECK(std::abs(groundAtLeft - expectedLeftLegY) <= 1.0f);
    CHECK(std::abs(groundAtRightLeg - expectedRightLegY) <= 1.0f);

    // Clipping the bottom-left corner off the solid rect creates a pentagon with exact ground-line intersections:
    // 1) left edge clip at (leftX, groundAtLeft), 2) bottom edge clip at (bottomClipX, rawBottomY) (both h == 0).
    const float rawBottomY = originY + static_cast<float>(fp.solidBounds.y + fp.solidBounds.h);
    const float bottomClipX = caster.footX + (rawBottomY - caster.footY) / caster.groundSlope;
    const float expectedLeftU = static_cast<float>(kAtlasX + fp.solidBounds.x) / kAtlasW;
    const float expectedLeftV = (static_cast<float>(kAtlasY) + (groundAtLeft - originY)) / kAtlasH;
    const float expectedBottomClipU = (static_cast<float>(kAtlasX) + (bottomClipX - originX)) / kAtlasW;
    const float expectedBottomClipV = static_cast<float>(kAtlasY + fp.solidBounds.y + fp.solidBounds.h) / kAtlasH;
    bool matchedLeftClip = false;
    bool matchedBottomClip = false;
    for (const auto& v : verts)
    {
        CHECK(v.position.x >= leftX - 1.0f);
        if (std::abs(v.position.x - leftX) < 0.05f && std::abs(v.position.y - groundAtLeft) < 0.05f)
        {
            CHECK(std::abs(v.tex_coord.x - expectedLeftU) < 0.002f);
            CHECK(std::abs(v.tex_coord.y - expectedLeftV) < 0.002f);
            matchedLeftClip = true;
        }
        if (std::abs(v.position.x - bottomClipX) < 0.05f && std::abs(v.position.y - rawBottomY) < 0.05f)
        {
            CHECK(std::abs(v.tex_coord.x - expectedBottomClipU) < 0.002f);
            CHECK(std::abs(v.tex_coord.y - expectedBottomClipV) < 0.002f);
            matchedBottomClip = true;
        }
    }
    CHECK(matchedLeftClip);
    CHECK(matchedBottomClip);
}
