#include "BattleAirTearing.h"
#include "ChessEftIds.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <memory_resource>

using KysChess::Battle::BattleVisualEvent;
using KysChess::Battle::BattleVisualEventType;

TEST_CASE("Air tearing is reserved for contacts from ultimate casts", "[battle][air_tearing]")
{
    BattleAirTearing tearing;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.skillId = 17;
    hit.visualEffectId = KysChess::EFT_QI_PROJECTILE;
    hit.through = true;
    hit.impactSceneShake = 10;
    tearing.addImpact(hit, {100, 100});
    CHECK(tearing.waves().empty());
    hit.ultimateCast = true;
    hit.impactSceneShake = 0;
    tearing.addImpact(hit, {100, 100});
    REQUIRE(tearing.waves().size() == 1);
    const auto piercing = tearing.waves().front();
    CHECK(piercing.position.z == 78.0f);

    hit.skillId = 49;
    hit.visualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
    hit.through = false;
    tearing.addImpact(hit, {200, 100});
    REQUIRE(tearing.waves().size() == 2);
    CHECK(tearing.waves().back().maxRadius > piercing.maxRadius);
    CHECK(tearing.waves().back().strength > piercing.strength);

    hit.skillId = 119;
    hit.visualEffectId = 249;
    hit.ultimateCast = false;
    tearing.addImpact(hit, {300, 100});
    CHECK(tearing.waves().size() == 2);
    hit.impactSceneShake = 10;
    hit.ultimateCast = true;
    tearing.addImpact(hit, {300, 100});
    REQUIRE(tearing.waves().size() == 3);
    CHECK(tearing.waves().back().strength > tearing.waves()[1].strength);
    hit.type = BattleVisualEventType::ProjectileMoved;
    tearing.addImpact(hit, {400, 100});
    CHECK(tearing.waves().size() == 3);
}

TEST_CASE("Air tearing coalesces a volley and bounds simultaneous waves", "[battle][air_tearing]")
{
    BattleAirTearing tearing;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.skillId = 49;
    hit.visualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
    hit.through = true;
    hit.ultimateCast = true;
    tearing.addImpact(hit, {100, 100});
    tearing.advance();
    hit.impactSceneShake = 10;
    tearing.addImpact(hit, {110, 100});
    REQUIRE(tearing.waves().size() == 1);
    CHECK(tearing.waves().front().ageFrames == 1);
    CHECK(tearing.waves().front().strength == Catch::Approx(5.0f));
    for (int i = 0; i < 12; ++i) tearing.addImpact(hit, {200.0f + i * 100, 100});
    REQUIRE(tearing.waves().size() == 8);
    CHECK(tearing.waves().front().position.x == 600);
    tearing.clear();
    CHECK(tearing.waves().empty());
}

TEST_CASE("Air tearing expands and fades only when the battle advances", "[battle][air_tearing]")
{
    BattleAirTearing tearing;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.skillId = 17;
    hit.visualEffectId = KysChess::EFT_QI_PROJECTILE;
    hit.ultimateCast = true;
    tearing.addImpact(hit, {100, 100});
    CHECK(BattleAirTearing::project(tearing.waves().front(), {640, 360}, 1).strength == 0);
    tearing.advance();
    tearing.advance();
    const auto early = BattleAirTearing::project(tearing.waves().front(), {640, 360}, 1);
    const auto paused = BattleAirTearing::project(tearing.waves().front(), {640, 360}, 1);
    CHECK(paused.radius == early.radius);
    CHECK(paused.strength == early.strength);
    tearing.advance();
    const auto later = BattleAirTearing::project(tearing.waves().front(), {640, 360}, 1);
    CHECK(later.radius > early.radius);
    CHECK(later.strength < early.strength);
    const auto zoomed = BattleAirTearing::project(tearing.waves().front(), {640, 360}, 2);
    CHECK(zoomed.radius == later.radius * 2);
    CHECK(zoomed.width == later.width * 2);
    CHECK(zoomed.strength == later.strength * 2);
    for (int i = 3; i < 18; ++i) tearing.advance();
    CHECK(tearing.waves().empty());
}

TEST_CASE("Air tearing refracts the ring band with bounded scene sampling", "[battle][air_tearing]")
{
    const Pointf canvas{1280, 720};
    const std::array rings{BattleAirTearingRing{{640, 360}, 60, 16, 3}};
    const auto center = BattleAirTearing::sourceSample({640, 360}, canvas, rings);
    CHECK(center.x == 640);
    CHECK(center.y == 360);
    const auto rim = BattleAirTearing::sourceSample({700, 360}, canvas, rings);
    CHECK(rim.x == Catch::Approx(703));
    CHECK(rim.y == 360);
    const auto opposite = BattleAirTearing::sourceSample({580, 360}, canvas, rings);
    CHECK(opposite.x == Catch::Approx(577));
    const auto outer = BattleAirTearing::sourceSample({800, 360}, canvas, rings);
    CHECK(outer.x == 800);
    const auto unaffected = BattleAirTearing::sourceSample({700, 360}, canvas, {});
    CHECK(unaffected.x == 700);

    std::vector<BattleAirTearingRing> overlapping(8, rings.front());
    const auto bounded = BattleAirTearing::sourceSample({700, 360}, canvas, overlapping);
    CHECK(bounded.x == Catch::Approx(705.0));
    const auto compression = BattleAirTearing::sourceSample({716, 360}, canvas, rings);
    CHECK(compression.x < 716);
    const std::array edgeRing{BattleAirTearingRing{{60, 360}, 60, 16, 10}};
    const auto edge = BattleAirTearing::sourceSample({0, 360}, canvas, edgeRing);
    CHECK(edge.x == 0);
    for (int y = 0; y <= 720; y += 12)
        for (int x = 0; x <= 1280; x += 12)
        {
            const auto source = BattleAirTearing::sourceSample({float(x), float(y)}, canvas, edgeRing);
            CHECK(source.x >= 0);
            CHECK(source.y >= 0);
            CHECK(source.x <= canvas.x);
            CHECK(source.y <= canvas.y);
        }
}

TEST_CASE("Air tearing only subdivides tiles near a visible ring", "[battle][air_tearing]")
{
    constexpr SDL_FPoint canvas{1280, 720};
    std::array rings{BattleAirTearingRing{{640, 360}, 60, 16, 0}};
    BattleAirTearingMesh mesh;
    std::array<std::byte, 1024> frameBuffer;
    std::pmr::monotonic_buffer_resource frameMemory(frameBuffer.data(), frameBuffer.size());
    CHECK_FALSE(mesh.build(canvas, rings, &frameMemory));
    rings.front().strength = 3;
    REQUIRE(mesh.build(canvas, rings, &frameMemory));
    REQUIRE(mesh.destination.size() == mesh.uv.size());
    CHECK(mesh.destination.size() < 4000);
    double coveredArea{};
    for (std::size_t triangle = 0; triangle < mesh.indices.size(); triangle += 3)
    {
        const auto a = mesh.destination[mesh.indices[triangle]];
        const auto b = mesh.destination[mesh.indices[triangle + 1]];
        const auto c = mesh.destination[mesh.indices[triangle + 2]];
        coveredArea += ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * .5;
    }
    CHECK(coveredArea == canvas.x * canvas.y);
    bool distorted{};
    for (std::size_t i = 0; i < mesh.destination.size(); ++i)
    {
        const auto point = mesh.destination[i];
        const auto sample = BattleAirTearing::sourceSample({point.x, point.y}, {canvas.x, canvas.y}, rings);
        CHECK(mesh.uv[i].x == Catch::Approx(sample.x / canvas.x));
        CHECK(mesh.uv[i].y == Catch::Approx(sample.y / canvas.y));
        distorted |= std::abs(mesh.uv[i].x - point.x / canvas.x) > 0.000001f
            || std::abs(mesh.uv[i].y - point.y / canvas.y) > 0.000001f;
    }
    CHECK(distorted);
    rings.front().center = {-500, 300};
    CHECK_FALSE(mesh.build(canvas, rings, &frameMemory));
    CHECK(mesh.indices.empty());
}

TEST_CASE("Air tearing lookup stays within a hundredth of a pixel of the analytic band", "[battle][air_tearing]")
{
    const Pointf canvas{1280, 720};
    const std::array rings{BattleAirTearingRing{{640, 360}, 60, 16, 3}};
    for (int i = -768; i <= 768; ++i)
    {
        const float bandDistance = i / 256.0f;
        const float x = 700.0f + bandDistance * 16;
        const float shift = 3 * (1 - 2 * bandDistance) * std::exp(-2 * bandDistance * bandDistance);
        const auto sample = BattleAirTearing::sourceSample({x, 360}, canvas, rings);
        CHECK(sample.x == Catch::Approx(x + shift).margin(.01f));
        CHECK(sample.y == 360);
    }
}
