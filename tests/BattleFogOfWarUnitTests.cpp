#include "BattleFogOfWar.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <utility>

namespace
{
BattleFogOfWar openMap()
{
    BattleFogOfWar fog;
    fog.reset(32, 10.0f, std::vector<std::uint8_t>(33 * 33));
    return fog;
}
}

TEST_CASE("Allies share circular sight with a soft edge", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}, Pointf{240, 100}};
    fog.updateVisibility(allies, 60);
    CHECK(fog.visible(allies[0]));
    CHECK(fog.visible(allies[1]));
    CHECK_FALSE(fog.visible({160, 100}));
    CHECK(fog.visibility({110, 100}) > fog.visibility({120, 100}));
    CHECK(fog.visibility({120, 100}) > fog.visibility({130, 100}));
    CHECK_FALSE(fog.visible({70, 165}));
    CHECK_FALSE(fog.visible({-1, 100}));
}

TEST_CASE("The entire battlefield starts explored and remains readable without allies", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}};
    std::vector<Color> shades;
    fog.writeTerrainShades(shades);
    const int nearAlly = 10 * fog.textureSize() + 7;
    const int farAway = 10 * fog.textureSize() + 24;
    const auto explored = shades.at(nearAlly);
    CHECK(explored.a > 0);
    CHECK(explored.a < 192);
    CHECK(shades.at(farAway).a == explored.a);
    fog.updateVisibility(allies, 60);
    fog.writeTerrainShades(shades);
    const auto lit = shades.at(nearAlly);
    REQUIRE(shades.size() == fog.textureSize() * fog.textureSize());
    for (int y = 0; y < fog.textureSize(); ++y)
        for (int x = 0; x < fog.textureSize(); ++x)
        {
            const float sight = fog.visibility({x * 10.0f, y * 10.0f});
            CHECK(shades[y * fog.textureSize() + x].a == static_cast<std::uint8_t>(std::lerp(150.f, 60.f, sight)));
        }
    fog.updateVisibility({}, 60);
    fog.writeTerrainShades(shades);
    CHECK_FALSE(fog.visible({70, 100}));
    CHECK(shades.at(nearAlly).a > lit.a);
    CHECK(shades.at(nearAlly).a == explored.a);
    CHECK(shades.at(farAway).a == explored.a);

    fog.reset(32, 10, std::vector<std::uint8_t>(33 * 33));
    fog.writeTerrainShades(shades);
    CHECK_FALSE(fog.visible({70, 100}));
    CHECK(shades.at(nearAlly).a == explored.a);
}

TEST_CASE("Walls reveal their face and occlude sight and light behind them", "[battle][fog]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    for (int y = 0; y <= 32; ++y) blockers[y * 33 + 12] = 1;
    fog.reset(32, 10, blockers);
    const std::array allies{Pointf{80, 100}, Pointf{160, 100}};
    const std::array lights{BattleFogLight{{80, 100}, 150, {255, 150, 60, 255}}};
    fog.updateVisibility(std::span(allies).first(1), 100);
    fog.setLights(lights);
    CHECK(fog.visible({120, 100}));
    CHECK_FALSE(fog.visible({140, 100}));

    fog.updateVisibility(allies, 100);
    CHECK(fog.visible({140, 100}));
    CHECK(fog.surfaceLight({100, 100}, true).diffuse.r > 0);
    CHECK(fog.surfaceLight({140, 100}, true).diffuse.r == 0);

    fog.reset(32, 10, std::vector<std::uint8_t>(33 * 33));
    fog.setLights(lights);
    CHECK(fog.surfaceLight({140, 100}, true).diffuse.r > 0);
}

TEST_CASE("A diagonal wall corner cannot leak sight", "[battle][fog]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    blockers[10 * 33 + 11] = 1;
    blockers[11 * 33 + 10] = 1;
    fog.reset(32, 10, blockers);
    const std::array allies{Pointf{100, 100}};
    fog.updateVisibility(allies, 100);
    CHECK_FALSE(fog.visible({120, 120}));
}

TEST_CASE("Transient light illuminates visible terrain without granting sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}};
    const std::array lights{BattleFogLight{{90, 100}, 150, {255, 150, 60, 255}}};
    fog.updateVisibility(allies, 60);
    fog.setLights(lights);
    const auto glow = fog.surfaceLight({90, 100}, true).diffuse;
    CHECK(glow.r > glow.g);
    CHECK(glow.g > glow.b);
    CHECK(fog.surfaceLight({250, 100}, true).diffuse.r == 0);
    CHECK_FALSE(fog.visible({180, 100}));
    const auto lit = fog.spriteLight({90, 100}, {255, 255, 255, 123});
    fog.setLights({});
    const auto ambient = fog.spriteLight({90, 100}, {255, 255, 255, 123});
    CHECK(lit.r == ambient.r);
    CHECK(lit.g == ambient.g);
    CHECK(lit.b == ambient.b);
    CHECK(lit.a == 123);
    CHECK(fog.surfaceLight({90, 100}, true).diffuse.r == 0);
}

TEST_CASE("Projectile glow fades across nearby body surfaces with the source color", "[battle][fog][lighting]")
{
    auto fog = openMap();
    const std::array lights{BattleFogLight{{100, 100, 78}, 150, {255, 150, 60, 255}, .28f, .85f}};
    fog.setLights(lights);
    CHECK(fog.hasLightInBounds({90, 90, 0}, {110, 110, 100}));
    const auto center = fog.surfaceLight({100, 100, 78}).diffuse;
    const auto near = fog.surfaceLight({100, 100, 89}).diffuse;
    const auto middle = fog.surfaceLight({100, 100, 100}).diffuse;
    const auto edge = fog.surfaceLight({100, 100, 111}).diffuse;
    CHECK(center.r > near.r);
    CHECK(near.r > middle.r);
    CHECK(middle.r > edge.r);
    CHECK(edge.r > 0);
    CHECK(center.r > center.g);
    CHECK(center.g > center.b);
    CHECK(middle.r > middle.g);
    CHECK(middle.g > middle.b);
    CHECK(fog.surfaceLight({100, 100, 228}).diffuse.r == 0);
    CHECK(fog.surfaceLight({100, 100, 0}).diffuse.r > 0);
    CHECK(fog.surfaceLight({250, 100, 78}).diffuse.r == 0);
    CHECK_FALSE(fog.visible({100, 100}));

    const std::array moved{BattleFogLight{{140, 100, 78}, 150, {60, 150, 255, 255}, .28f, .85f}};
    fog.setLights(moved);
    const auto passing = fog.surfaceLight({140, 100, 78}).diffuse;
    CHECK(passing.b > passing.g);
    CHECK(passing.g > passing.r);
    CHECK(passing.b > fog.surfaceLight({100, 100, 78}).diffuse.b);
    CHECK_FALSE(fog.visible({140, 100}));
}

TEST_CASE("Overlapping projectile lights retain a bounded strongest tint", "[battle][fog][lighting]")
{
    auto fog = openMap();
    const BattleFogLight warm{{100, 100, 78}, 150, {255, 150, 60, 255}, .28f, .85f};
    fog.setLights(std::array{warm});
    const auto single = fog.surfaceLight(warm.position).diffuse;
    std::vector<BattleFogLight> crowd(20, warm);
    crowd.push_back({warm.position, 150, {60, 150, 255, 255}, .28f, .6f});
    fog.setLights(crowd);
    const auto overlapping = fog.surfaceLight(warm.position).diffuse;
    CHECK(overlapping.r >= single.r);
    CHECK(overlapping.g >= single.g);
    CHECK(overlapping.b >= single.b);

    crowd.front().actorStrength = 5;
    fog.setLights(crowd);
    const auto capped = fog.surfaceLight(warm.position).diffuse;
    CHECK(capped.r <= 220);
    CHECK(capped.r > capped.g);
    CHECK(capped.g > capped.b);
}

TEST_CASE("Walls occlude body glow and ground lights do not illuminate bodies", "[battle][fog][lighting]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    for (int y = 0; y <= 32; ++y) blockers[y * 33 + 12] = 1;
    fog.reset(32, 10, blockers);
    const std::array lights{BattleFogLight{{100, 100, 78}, 150, {255, 150, 60, 255}, .28f, .85f}};
    fog.setLights(lights);
    CHECK(fog.surfaceLight({110, 100, 78}).diffuse.r > 0);
    CHECK(fog.surfaceLight({140, 100, 78}).diffuse.r == 0);

    const std::array groundOnly{BattleFogLight{{100, 100, 78}, 150, {255, 150, 60, 255}, .28f}};
    fog.setLights(groundOnly);
    CHECK_FALSE(fog.hasLightInBounds({90, 90, 0}, {110, 110, 100}));
    CHECK(fog.hasLightInBounds({90, 90, 0}, {110, 110, 100}, true));
    CHECK(fog.surfaceLight({100, 100, 78}).diffuse.r == 0);
    fog.setLights({});
    CHECK_FALSE(fog.hasLightInBounds({90, 90, 0}, {110, 110, 100}, true));
}

TEST_CASE("Sprite light culling includes a lit edge even when the anchor is far away", "[battle][fog][lighting]")
{
    auto fog = openMap();
    const BattleFogLight light{{100, 100, 80}, 40, {255, 255, 255, 255}, 0, 1};
    fog.setLights(std::span(&light, 1));
    CHECK(fog.hasLightInBounds({130, 100, 0}, {280, 100, 90}));
    CHECK_FALSE(fog.hasLightInBounds({130, 130, 0}, {280, 200, 90}));
    CHECK_FALSE(fog.hasLightInBounds({80, 80, 120}, {120, 120, 240}));
    CHECK_FALSE(fog.hasLightInBounds({80, 80, 0}, {120, 120, 90}, true));
}

TEST_CASE("Prepared actor light columns preserve point samples across heights and walls", "[battle][fog][lighting]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    for (int y = 0; y <= 32; ++y) blockers[y * 33 + 12] = 1;
    fog.reset(32, 10, std::move(blockers));
    const std::array lights{
        BattleFogLight{{100, 100, 60}, 70, {255, 150, 60, 255}, .2f, .85f},
        BattleFogLight{{100, 100, 60}, 70, {60, 150, 255, 255}, .3f, .85f},
        BattleFogLight{{150, 100, 110}, 52, {150, 255, 60, 255}, 0, .65f},
        BattleFogLight{{144, 100, 0}, 80, {255, 255, 255, 255}, 1, 0},
        BattleFogLight{{144, 100, 300}, 100, {255, 255, 255, 255}, 0, 1},
    };
    fog.setLights(lights);
    BattleFogOfWar::ActorLightColumn column;
    const auto channels = [](Color c) { return std::array{c.r, c.g, c.b, c.a}; };
    for (float x : {-1.0f, 100.0f, 119.5f, 120.0f, 143.5f, 144.0f, 175.0f, 325.0f})
    {
        fog.prepareActorLightColumn(x, 100, -20, 150, column);
        for (float z = -20; z <= 150; z += 2.5f)
        {
            const auto expected = fog.surfaceLight({x, 100, z});
            const auto actual = column.sample(z);
            CHECK(channels(actual.diffuse) == channels(expected.diffuse));
            CHECK(channels(actual.scatter) == channels(expected.scatter));
        }
    }
}

TEST_CASE("Map edges and fractional positions retain shared sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{0, 0}, Pointf{320, 320}, Pointf{125, 125}};
    fog.updateVisibility(allies, 60);
    for (const auto& ally : allies) CHECK(fog.visible(ally));
    CHECK(fog.visibility({126, 125}) > 0.9f);
    CHECK_FALSE(fog.visible({321, 320}));
}

TEST_CASE("Combat reveal keeps an enemy readable without opening terrain sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}};
    fog.updateVisibility(allies, 60);
    const Pointf enemy{240, 100};
    const float sight = fog.visibility(enemy);
    const auto hidden = fog.spriteLight(enemy, {255, 200, 160, 225});
    const auto revealed = fog.spriteLight(enemy, {255, 200, 160, 225}, true);
    CHECK(revealed.r > hidden.r);
    CHECK(revealed.r >= 209);
    CHECK(revealed.a == 225);
    CHECK_FALSE(fog.visible(enemy));
    CHECK(fog.visibility(enemy) == sight);
}

TEST_CASE("Fog reuses visibility until an ally moves on the ground or sight changes", "[battle][fog]")
{
    auto fog = openMap();
    std::array allies{Pointf{100, 100}};
    CHECK(fog.updateVisibility(allies, 60));
    allies.front().z = 20;
    CHECK_FALSE(fog.updateVisibility(allies, 60));
    allies.front().x = 140;
    CHECK(fog.updateVisibility(allies, 60));
    CHECK_FALSE(fog.visible({65, 100}));
    CHECK(fog.updateVisibility(allies, 100));
    CHECK(fog.visible({65, 100}));
    CHECK(fog.updateVisibility({}, 100));
    CHECK_FALSE(fog.visible(allies.front()));
    fog.reset(32, 10, std::vector<std::uint8_t>(33 * 33));
    CHECK(fog.updateVisibility({}, 100));
}

TEST_CASE("Fog skips visibility rebuilds when ally motion stays within tolerance", "[battle][fog]")
{
    auto fog = openMap();
    std::array allies{Pointf{100, 100}};
    CHECK(fog.updateVisibility(allies, 60, 4.0f));
    allies.front().x = 103.0f;
    allies.front().y = 102.0f;
    CHECK_FALSE(fog.updateVisibility(allies, 60, 4.0f));
    allies.front().x = 105.0f;
    CHECK(fog.updateVisibility(allies, 60, 4.0f));
    CHECK_FALSE(fog.hasLights());
    BattleFogOfWar::ActorLightColumn column;
    fog.prepareActorLightColumn(100, 100, 0, 100, column);
    CHECK(column.empty());
}

TEST_CASE("Fog recomputes visibility when a short move crosses a visibility cell boundary beside a blocker", "[battle][fog]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33, 0);
    // Place a blocker at cell (11, 10) so crossing the rounding boundary changes line-of-sight between (10, 10) and (11, 11).
    blockers[10 * 33 + 11] = 1;
    fog.reset(32, 10, blockers);

    std::array allies{Pointf{104.4f, 100.0f}};
    CHECK(fog.updateVisibility(allies, 60.0f, 4.0f));
    const float beforeBehindWall = fog.visibility({130.0f, 100.0f});

    // Move only 1 unit (well within the 4-unit distance tolerance), but cross the round(x / 10) cell boundary at 105.0.
    allies.front().x = 105.4f;
    CHECK(fog.updateVisibility(allies, 60.0f, 4.0f));
    CHECK(fog.visibility({130.0f, 100.0f}) >= beforeBehindWall);
}

TEST_CASE("Lights remain continuous across bucket boundaries and move between buckets", "[battle][fog][lighting]")
{
    auto fog = openMap();
    BattleFogLight light{{140, 140, 50}, 42, {255, 150, 60, 255}, 1, 1};
    fog.setLights(std::span(&light, 1));
    const auto left = fog.surfaceLight({135, 140, 50}).diffuse;
    const auto right = fog.surfaceLight({145, 140, 50}).diffuse;
    CHECK(left.r > 0);
    CHECK(right.r == left.r);
    light.position = {310, 310, 50};
    fog.setLights(std::span(&light, 1));
    CHECK(fog.surfaceLight({145, 140, 50}).diffuse.r == 0);
    CHECK(fog.surfaceLight({320, 320, 50}).diffuse.r > 0);
}
