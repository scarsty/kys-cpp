#include "BattleWugongVfx.h"
#include "BattleStatusVfx.h"

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cmath>

using namespace KysChess;
using namespace KysChess::Battle;

TEST_CASE("Every martial family has bounded finite cast flight contact and cancellation geometry", "[battle][vfx]")
{
    for (int i = 0; i <= static_cast<int>(BattleVfxFamily::Protection); ++i)
        for (auto phase : {BattleVfxPhase::Cast, BattleVfxPhase::Flight, BattleVfxPhase::Impact, BattleVfxPhase::Cancel})
            for (int frame : {0, 4, 12, 23})
            {
                const BattleVfxProfile profile{static_cast<BattleVfxFamily>(i), {184, 225, 255, 255}};
                const auto geometry = battleWugongVfx(profile, phase, frame, 24, true);
                REQUIRE_FALSE(geometry.empty());
                CHECK(geometry.size() < 500);
                for (const auto& line : geometry)
                {
                    CHECK(std::isfinite(line.from.x));
                    CHECK(std::isfinite(line.from.y));
                    CHECK(std::abs(line.from.x) < 240);
                    CHECK(std::abs(line.from.y) < 240);
                    CHECK(line.width > 0);
                }
                CHECK(battleWugongVfx(profile, phase, 24, 24).empty());
            }
}

TEST_CASE("Martial categories and signature skills choose distinct silhouettes", "[battle][vfx]")
{
    CHECK(battleWugongVfxProfile(999, 1).family == BattleVfxFamily::Palm);
    CHECK(battleWugongVfxProfile(999, 2).family == BattleVfxFamily::Sword);
    CHECK(battleWugongVfxProfile(999, 3).family == BattleVfxFamily::Blade);
    CHECK(battleWugongVfxProfile(999, 4).family == BattleVfxFamily::Staff);
    CHECK(battleWugongVfxProfile(26, 1).family == BattleVfxFamily::Dragon);
    CHECK(battleWugongVfxProfile(79, 4).family == BattleVfxFamily::Whip);
    CHECK(battleWugongVfxProfile(92, 0).family == BattleVfxFamily::Sound);
    CHECK(battleWugongVfxProfile(49, 1).color.g > battleWugongVfxProfile(17, 1).color.g);
}

TEST_CASE("Status cues freeze with simulation frames and expire after real removal", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    BattleStatusVfxUnit unit;
    unit.unitId = 0;
    auto units = std::array{unit};
    vfx.synchronize(0, units, {});
    CHECK(vfx.geometry(0).empty());
    units[0].marks[static_cast<size_t>(BattleStatusKind::Poison)] = 3;
    vfx.synchronize(1, units, {});
    const auto applied = vfx.geometry(0);
    REQUIRE_FALSE(applied.empty());
    vfx.synchronize(1, units, {});
    CHECK(vfx.geometry(0).size() == applied.size());
    units[0].marks.fill(0);
    vfx.synchronize(30, units, {});
    CHECK_FALSE(vfx.geometry(0).empty());
    vfx.synchronize(54, units, {});
    CHECK(vfx.geometry(0).empty());
}

TEST_CASE("Poison tick and healing cues use settled event metadata without inventing damage", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    BattleStatusVfxUnit unit;
    unit.unitId = 0;
    const auto units = std::array{unit};
    vfx.synchronize(0, units, {});
    BattleLogEvent damage;
    damage.type = BattleLogEventType::Damage;
    damage.targetUnitId = 0;
    damage.amount = 12;
    auto logs = std::array{damage};
    vfx.synchronize(1, units, logs);
    CHECK(vfx.geometry(0).empty());
    logs[0].damageKind = BattleDamageKind::Poison;
    vfx.synchronize(2, units, logs);
    const auto poison = vfx.geometry(0);
    REQUIRE_FALSE(poison.empty());
    logs[0].type = BattleLogEventType::Heal;
    logs[0].statusId = BattleStatusSemanticId::None;
    vfx.synchronize(3, units, logs);
    CHECK(vfx.geometry(0).size() > poison.size());
    auto dead = units;
    dead[0].alive = false;
    vfx.synchronize(4, dead, logs);
    CHECK(vfx.geometry(0).empty());
}
