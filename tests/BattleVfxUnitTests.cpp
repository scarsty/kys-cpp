#include "BattleWugongVfx.h"
#include "BattleStatusVfx.h"
#include "ChessEftIds.h"
#include "battle/BattleWaveGeometry.h"

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cmath>

using namespace KysChess;
using namespace KysChess::Battle;

TEST_CASE("Every registered martial family resolves all phases without entering status asset ranges", "[battle][vfx]")
{
    for (int i = 0; i < static_cast<int>(BattleVfxFamily::Count); ++i)
    {
        const auto family = static_cast<BattleVfxFamily>(i);
        for (const auto phase : {BattleVfxPhase::Cast, BattleVfxPhase::Flight, BattleVfxPhase::Impact, BattleVfxPhase::Dissipate})
        {
            const int id = battleWugongEftId(family, phase);
            const auto profile = battleWugongVfxProfile(id);
            REQUIRE(profile);
            CHECK(profile->family == family);
            CHECK(battleWugongEftId(*profile, phase) == id);
        }
    }
    for (int id = 320; id <= 332; ++id) CHECK_FALSE(battleVfxFamilyForEft(id));
}

TEST_CASE("Preloading follows the renderer through aliased strikes, waves and independent EFTs", "[battle][vfx]")
{
    std::set<int> assets;
    collectBattleVfxAssets(assets, -1);
    CHECK(assets.empty());
    collectBattleVfxAssets(assets, EFT_BLOCK);
    CHECK(assets == std::set<int>{EFT_BLOCK});
    for (int id : {EFT_QI_PROJECTILE, EFT_MERIDIAN_PROJECTILE, EFT_PALM_PROJECTILE, EFT_SHIELD_BLAST})
    {
        const auto profile = battleWugongVfxProfile(id).value();
        collectBattleVfxAssets(assets, id);
        CHECK(assets.contains(id));
        for (auto phase : {BattleVfxPhase::Cast, BattleVfxPhase::Flight, BattleVfxPhase::Impact,
            BattleVfxPhase::Dissipate, BattleVfxPhase::Strike})
            CHECK(assets.contains(battleWugongEftId(profile, phase)));
    }
    const auto family = BattleVfxFamily::Eft390;
    collectBattleVfxAssets(assets, battleWugongEftId(family, BattleVfxPhase::Flight));
    CHECK(assets.contains(battleWaveEftId(family)));
    CHECK_FALSE(assets.contains(battleWaveEftId(BattleVfxFamily::Eft362)));

    assets.clear();
    collectBattleVfxAssets(assets, battleWugongEftId(BattleVfxFamily::Eft249, BattleVfxPhase::Flight), true);
    CHECK(assets.contains(battleWaveEftId(BattleVfxFamily::Eft249)));
}

TEST_CASE("Rendered wave front follows the same radial and fan contact geometry", "[battle][vfx][wave]")
{
    const Pointf origin{140, 220};
    const float fanSlope = 0.5f;
    for (const auto style : {BattleAttackForm::Fan, BattleAttackForm::Ring})
        for (const Pointf direction : {Pointf{1, 0}, Pointf{0, 1}, Pointf{-1, 0}, Pointf{0, -1}})
            for (int i = 0; i <= 24; ++i)
            {
                const auto point = battleWaveFrontPoint(style, origin, direction, 180, i / 24.0f, fanSlope);
                CHECK(battleWaveContacts(style, origin, direction, 175, 185, .01f, point, fanSlope));
                CHECK_FALSE(battleWaveContacts(style, origin, direction, 100, 120, 1, point, fanSlope));
            }
    CHECK_FALSE(battleWaveContacts(BattleAttackForm::Fan, origin, {1, 0}, 175, 185, 1,
        origin + Pointf{-180, 0}, fanSlope));
    CHECK_FALSE(battleWaveContacts(BattleAttackForm::Fan, origin, {1, 0}, 175, 185, 1,
        origin + Pointf{140, 110}, fanSlope));
}

TEST_CASE("EFT asset families choose silhouettes without skill IDs or martial categories", "[battle][vfx]")
{
    for (const auto family : {BattleVfxFamily::Eft241, BattleVfxFamily::Eft249, BattleVfxFamily::Eft253,
        BattleVfxFamily::Eft257, BattleVfxFamily::Eft289, BattleVfxFamily::Eft261, BattleVfxFamily::Eft269})
    {
        const int eft = battleWugongEftId(family, BattleVfxPhase::Flight);
        const auto profile = battleWugongVfxProfile(eft);
        REQUIRE(profile);
        CHECK(profile->family == family);
        CHECK(battleWugongEftId(*profile, BattleVfxPhase::Flight) == eft);
    }
    CHECK_FALSE(battleWugongVfxProfile(999));
}

TEST_CASE("Status cues freeze with simulation frames and expire after real removal", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    BattleStatusVfxUnit unit;
    unit.unitId = 0;
    auto units = std::array{unit};
    vfx.synchronize(0, units, {}, {});
    CHECK(vfx.sprites(0).empty());
    units[0].marks[static_cast<size_t>(BattleStatusKind::Poison)] = 3;
    vfx.synchronize(1, units, {}, {});
    const auto applied = vfx.sprites(0);
    REQUIRE_FALSE(applied.empty());
    vfx.synchronize(1, units, {}, {});
    CHECK(vfx.sprites(0).size() == applied.size());
    units[0].marks.fill(0);
    vfx.synchronize(30, units, {}, {});
    CHECK_FALSE(vfx.sprites(0).empty());
    vfx.synchronize(54, units, {}, {});
    CHECK(vfx.sprites(0).empty());
}

TEST_CASE("Poison tick and healing cues use settled event metadata without inventing damage", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    BattleStatusVfxUnit unit;
    unit.unitId = 0;
    const auto units = std::array{unit};
    vfx.synchronize(0, units, {}, {});
    BattleLogEvent damage;
    damage.type = BattleLogEventType::Damage;
    damage.targetUnitId = 0;
    damage.amount = 12;
    auto logs = std::array{damage};
    vfx.synchronize(1, units, logs, {});
    CHECK(vfx.sprites(0).empty());
    logs[0].damageKind = BattleDamageKind::Poison;
    vfx.synchronize(2, units, logs, {});
    const auto poison = vfx.sprites(0);
    REQUIRE_FALSE(poison.empty());
    logs[0].type = BattleLogEventType::Heal;
    logs[0].statusId = BattleStatusSemanticId::None;
    vfx.synchronize(3, units, logs, {});
    REQUIRE(vfx.sprites(0).size() == 2);
    CHECK(vfx.sprites(0).back().eftId == EFT_HEAL);
    CHECK(vfx.sprites(0).back().alpha == 1);
    auto dead = units;
    dead[0].alive = false;
    vfx.synchronize(4, dead, logs, {});
    CHECK(vfx.sprites(0).empty());
}

TEST_CASE("Dense statuses coalesce by channel and keep treatment independent", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    std::array<BattleStatusVfxUnit, 1> units;
    units[0].unitId = 0;
    vfx.synchronize(0, units, {}, {});
    units[0].marks.fill(5);
    units[0].shield = 200;
    vfx.synchronize(1, units, {}, {});
    const auto sprites = vfx.sprites(0);
    REQUIRE(sprites.size() == 1);
    for (const auto& sprite : sprites)
    {
        CHECK(sprite.scale <= 1.2f);
        CHECK(sprite.alpha == 1);
    }
    vfx.synchronize(30, units, {}, {});
    CHECK(vfx.sprites(0).empty());
}

TEST_CASE("A dense status burst shows one priority cue plus healing and repeat ticks leave a quiet interval", "[battle][vfx]")
{
    BattleStatusVfx vfx;
    std::array<BattleStatusVfxUnit, 1> units;
    units[0].unitId = 0;
    vfx.synchronize(0, units, {}, {});
    units[0].marks.fill(3);
    units[0].shield = 100;
    BattleLogEvent heal;
    heal.type = BattleLogEventType::Heal;
    heal.targetUnitId = 0;
    heal.amount = 20;
    auto mana = heal;
    mana.resourceId = BattleResourceSemanticId::MagicPoints;
    vfx.synchronize(1, units, std::array{heal, mana}, {});
    const auto sprites = vfx.sprites(0);
    REQUIRE(sprites.size() == 2);
    CHECK(sprites.back().eftId == EFT_HEAL);
    CHECK(sprites.back().alpha == 1);

    vfx.clear();
    vfx.synchronize(0, units, {}, {});
    BattleLogEvent tick;
    tick.type = BattleLogEventType::Damage;
    tick.targetUnitId = 0;
    tick.amount = 2;
    tick.damageKind = BattleDamageKind::Poison;
    vfx.synchronize(1, units, std::array{tick}, {});
    REQUIRE(vfx.sprites(0).size() == 1);
    vfx.synchronize(10, units, std::array{tick}, {});
    CHECK(vfx.sprites(0).empty());
    vfx.synchronize(34, units, std::array{tick}, {});
    CHECK(vfx.sprites(0).size() == 1);
}
