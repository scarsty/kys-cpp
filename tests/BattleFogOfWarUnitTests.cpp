#include "BattleFogOfWar.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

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
    fog.update(allies, 60, {});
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
    const auto explored = fog.terrainShade({70, 100});
    CHECK(explored.a > 0);
    CHECK(explored.a < 192);
    CHECK(fog.terrainShade({240, 100}).a == explored.a);
    fog.update(allies, 60, {});
    const auto lit = fog.terrainShade({70, 100});
    fog.update({}, 60, {});
    CHECK_FALSE(fog.visible({70, 100}));
    CHECK(fog.terrainShade({70, 100}).a > lit.a);
    CHECK(fog.terrainShade({70, 100}).a == explored.a);
    CHECK(fog.terrainShade({240, 100}).a == explored.a);

    fog.reset(32, 10, std::vector<std::uint8_t>(33 * 33));
    CHECK_FALSE(fog.visible({70, 100}));
    CHECK(fog.terrainShade({70, 100}).a == explored.a);
}

TEST_CASE("Walls reveal their face and occlude sight and light behind them", "[battle][fog]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    for (int y = 0; y <= 32; ++y) blockers[y * 33 + 12] = 1;
    fog.reset(32, 10, blockers);
    const std::array allies{Pointf{80, 100}, Pointf{160, 100}};
    const std::array lights{BattleFogLight{{80, 100}, 150, {255, 150, 60, 255}}};
    fog.update(std::span(allies).first(1), 100, lights);
    CHECK(fog.visible({120, 100}));
    CHECK_FALSE(fog.visible({140, 100}));

    fog.update(allies, 100, lights);
    CHECK(fog.visible({140, 100}));
    CHECK(fog.lightGlow({100, 100}).r > 0);
    CHECK(fog.lightGlow({140, 100}).r == 0);
}

TEST_CASE("A diagonal wall corner cannot leak sight", "[battle][fog]")
{
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(33 * 33);
    blockers[10 * 33 + 11] = 1;
    blockers[11 * 33 + 10] = 1;
    fog.reset(32, 10, blockers);
    const std::array allies{Pointf{100, 100}};
    fog.update(allies, 100, {});
    CHECK_FALSE(fog.visible({120, 120}));
}

TEST_CASE("Transient light illuminates visible terrain without granting sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}};
    const std::array lights{BattleFogLight{{90, 100}, 150, {255, 150, 60, 255}}};
    fog.update(allies, 60, lights);
    const auto glow = fog.lightGlow({90, 100});
    CHECK(glow.r > glow.g);
    CHECK(glow.g > glow.b);
    CHECK(fog.lightGlow({180, 100}).r == 0);
    CHECK_FALSE(fog.visible({180, 100}));
    const auto lit = fog.spriteLight({90, 100}, {255, 255, 255, 123});
    fog.update(allies, 60, {});
    const auto ambient = fog.spriteLight({90, 100}, {255, 255, 255, 123});
    CHECK(lit.r > ambient.r);
    CHECK(lit.a == 123);
    CHECK(fog.lightGlow({90, 100}).r == 0);
}

TEST_CASE("Map edges and fractional positions retain shared sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{0, 0}, Pointf{320, 320}, Pointf{125, 125}};
    fog.update(allies, 60, {});
    for (const auto& ally : allies) CHECK(fog.visible(ally));
    CHECK(fog.visibility({126, 125}) > 0.9f);
    CHECK_FALSE(fog.visible({321, 320}));
}

TEST_CASE("Combat reveal keeps an enemy readable without opening terrain sight", "[battle][fog]")
{
    auto fog = openMap();
    const std::array allies{Pointf{70, 100}};
    fog.update(allies, 60, {});
    const Pointf enemy{240, 100};
    const auto shade = fog.terrainShade(enemy);
    const auto hidden = fog.spriteLight(enemy, {255, 200, 160, 225});
    const auto revealed = fog.spriteLight(enemy, {255, 200, 160, 225}, true);
    CHECK(revealed.r > hidden.r);
    CHECK(revealed.r >= 209);
    CHECK(revealed.a == 225);
    CHECK_FALSE(fog.visible(enemy));
    CHECK(fog.terrainShade(enemy).a == shade.a);
}
