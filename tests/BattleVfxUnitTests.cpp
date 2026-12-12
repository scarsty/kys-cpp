#include "BattleWugongVfx.h"
#include "BattleSceneRenderMath.h"
#include "BattlePresentationEffects.h"
#include "BattleStatusVfx.h"
#include "ChessEftIds.h"
#include "ChessGameContent.h"
#include "battle/BattleWaveGeometry.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{
struct ScopedVfxCatalogReset
{
    ScopedVfxCatalogReset() { setBattleVfxMetadataReader({}); }
    ~ScopedVfxCatalogReset() { setBattleVfxMetadataReader({}); }
};

constexpr std::string_view kSampleWugongJson = R"({
  "version": 1,
  "signature": false,
  "light": [166, 148, 121],
  "bodyLength": 148,
  "phases": {
    "cast":      { "start": 0,  "count": 10, "scale": [0.62, 0.62], "alpha": 0.90 },
    "flight":    { "start": 10, "count": 16, "scale": [0.54, 0.46], "alpha": 1.00 },
    "impact":    { "start": 26, "count": 16, "scale": [0.74, 0.74], "alpha": 1.00 },
    "dissipate": { "start": 42, "count": 10, "scale": [0.78, 0.78], "alpha": 0.85 },
    "wave":      { "start": 52, "count": 16, "scale": [1.00, 1.00], "alpha": 1.00 }
  }
})";

constexpr std::string_view kSampleCommonJson = R"({
  "version": 1,
  "clips": {
    "block":          { "start": 0,   "count": 18 },
    "evade":          { "start": 18,  "count": 18 },
    "death_blast":    { "start": 36,  "count": 14 },
    "rescue_counter": { "start": 50,  "count": 14 },
    "five_wheel":     { "start": 64,  "count": 13 },
    "poison_spread":  { "start": 77,  "count": 18 },
    "area_fire":      { "start": 95,  "count": 20 },
    "area_sand":      { "start": 115, "count": 16 },
    "area_ward":      { "start": 131, "count": 16 },
    "melee_contact":  { "start": 147, "count": 12 },
    "ground_slam":    { "start": 159, "count": 20 },
    "status_applied": { "start": 179, "count": 24 },
    "status_tick":    { "start": 203, "count": 24 },
    "status_removed": { "start": 227, "count": 24 },
    "status_break":   { "start": 251, "count": 24 },
    "status_mana":    { "start": 275, "count": 24 },
    "status_guard":   { "start": 299, "count": 24 },
    "cue_heal":       { "start": 323, "count": 10 },
    "cue_positive":   { "start": 333, "count": 15 },
    "cue_cleanse":    { "start": 348, "count": 15 },
    "cue_sword":      { "start": 363, "count": 12 },
    "cue_guardian":   { "start": 375, "count": 12 },
    "cue_fire":       { "start": 387, "count": 12 },
    "default_wave":   { "start": 399, "count": 16 }
  }
})";

constexpr std::string_view kSignatureWithStrikeJson = R"({
  "version": 1,
  "signature": true,
  "light": [204, 169, 108],
  "bodyLength": 150,
  "phases": {
    "cast":      { "start": 0,  "count": 8,  "scale": [0.80, 0.80], "alpha": 0.90 },
    "flight":    { "start": 8,  "count": 8,  "scale": [0.65, 1.50], "alpha": 1.00 },
    "impact":    { "start": 16, "count": 10, "scale": [0.82, 0.82], "alpha": 1.00 },
    "dissipate": { "start": 26, "count": 10, "scale": [0.78, 0.78], "alpha": 0.85 },
    "strike":    { "start": 36, "count": 16, "scale": [0.74, 0.74], "alpha": 1.00 }
  }
})";
} // namespace

TEST_CASE("Self-contained VFX package JSON parses phases, optional wave, light color, and body length", "[battle][vfx]")
{
    const auto profile = parseBattleVfxProfile(241, kSampleWugongJson);
    REQUIRE(profile);
    CHECK(profile->id == 241);
    CHECK_FALSE(profile->signature);
    CHECK(profile->shadow == BattleVfxShadow::None);
    std::string solid(kSampleWugongJson);
    solid.insert(1, R"("shadow":"shaft",)");
    const auto shaft = parseBattleVfxProfile(241, solid);
    REQUIRE(shaft);
    CHECK(shaft->shadow == BattleVfxShadow::Shaft);
    solid.replace(solid.find("shaft"), 5, "blade");
    const auto blade = parseBattleVfxProfile(241, solid);
    REQUIRE(blade);
    CHECK(blade->shadow == BattleVfxShadow::Blade);
    solid.replace(solid.find("blade"), 5, "invalid");
    CHECK_FALSE(parseBattleVfxProfile(241, solid));
    CHECK(profile->color.r == 166);
    CHECK(profile->color.g == 148);
    CHECK(profile->color.b == 121);
    CHECK(profile->cast.start == 0);
    CHECK(profile->cast.count == 10);
    CHECK(profile->flight.start == 10);
    CHECK(profile->flight.count == 16);
    CHECK(profile->impact.start == 26);
    CHECK(profile->dissipate.start == 42);
    REQUIRE(profile->wave);
    CHECK(profile->wave->start == 52);
    CHECK(profile->wave->count == 16);
    CHECK(battleWugongClip(*profile, BattleVfxPhase::Strike).start == profile->flight.start);
    CHECK_FALSE(profile->link);
    std::string linked(kSampleWugongJson);
    linked.insert(linked.find("\"wave\""), R"("link": {"start": 68, "count": 1},)");
    CHECK_FALSE(parseBattleVfxProfile(EFT_GO_STONES, linked, 68));
    const auto chain = parseBattleVfxProfile(EFT_GO_STONES, linked, 69);
    REQUIRE(chain);
    REQUIRE(chain->link);
    CHECK(chain->link->start == 68);
    linked.insert(linked.find("\"wave\""), R"("spark": {"start": 69, "count": 1},)");
    CHECK_FALSE(parseBattleVfxProfile(EFT_GO_STONES, linked, 69));
    const auto withSpark = parseBattleVfxProfile(EFT_GO_STONES, linked, 70);
    REQUIRE(withSpark);
    REQUIRE(withSpark->spark);
    CHECK(withSpark->spark->start == 69);
    CHECK(std::abs(battleWugongBodyLength(*profile) - 148.0f * 0.54f) < 0.01f);

    CHECK_FALSE(parseBattleVfxProfile(241, "{}"));
    CHECK_FALSE(parseBattleVfxProfile(241, ""));
    // Reject out-of-range clip bounds when frameCount is provided.
    CHECK(parseBattleVfxProfile(241, kSampleWugongJson, 68).has_value());
    CHECK_FALSE(parseBattleVfxProfile(241, kSampleWugongJson, 67).has_value());

    const auto sig = parseBattleVfxProfile(EFT_QI_PROJECTILE, kSignatureWithStrikeJson, 52);
    REQUIRE(sig);
    CHECK(sig->signature);
    CHECK(battleWugongClip(*sig, BattleVfxPhase::Impact).start == 16);
    CHECK(battleWugongClip(*sig, BattleVfxPhase::Strike).start == 36);
    CHECK(battleWugongClip(*sig, BattleVfxPhase::Strike).count == 16);

    const auto common = parseBattleCommonVfxPackage(kSampleCommonJson, 415);
    REQUIRE(common);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::Block)].start == 0);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::Block)].count == 18);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::RescueCounter)].count == 14);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::FiveWheel)].count == 13);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::PoisonSpread)].count == 18);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::DefaultWave)].start == 399);
    CHECK(common->clips[static_cast<size_t>(BattleCommonVfx::DefaultWave)].count == 16);
    CHECK_FALSE(parseBattleCommonVfxPackage(kSampleCommonJson, 414));
    CHECK_FALSE(parseBattleCommonVfxPackage("{}"));
}

TEST_CASE("Runtime metadata reader loads and caches wugong and common packages on demand", "[battle][vfx]")
{
    ScopedVfxCatalogReset guard;
    int reads = 0;
    setBattleVfxMetadataReader([&](std::string_view groupPath) -> BattleVfxMetadata {
        ++reads;
        if (groupPath == BattleCommonVfxGroup) return {std::string(kSampleCommonJson), 415};
        if (groupPath == "battle_vfx/297") return {std::string(kSampleWugongJson), 68};
        return {};
    });

    const auto shield = battleWugongVfxProfile(EFT_SHIELD_BLAST);
    REQUIRE(shield);
    CHECK(shield->id == EFT_SHIELD_BLAST_VFX);
    CHECK(reads == 1);

    // Second lookup hits cache without reading again.
    CHECK(battleWugongVfxProfile(EFT_SHIELD_BLAST_VFX).has_value());
    CHECK(reads == 1);

    // Common effects never resolve as wugong profiles and do not touch the reader.
    CHECK_FALSE(battleWugongVfxProfile(EFT_BLOCK));
    CHECK_FALSE(battleWugongVfxProfile(EFT_HEAL));
    CHECK_FALSE(battleWugongVfxProfile(EFT_RESCUE_COUNTER));
    CHECK_FALSE(battleWugongVfxProfile(EFT_FIVE_WHEEL));
    CHECK_FALSE(battleWugongVfxProfile(EFT_POISON_SPREAD));
    CHECK(reads == 1);

    // Missing packages are read once per catalog lifetime.
    CHECK_FALSE(battleWugongVfxProfile(999));
    CHECK(reads == 2);
    CHECK_FALSE(battleWugongVfxProfile(999));

    const auto wave = battleCommonVfxClip(BattleCommonVfx::DefaultWave);
    CHECK(wave.start == 399);
    CHECK(wave.count == 16);
    CHECK(reads == 3);
}

TEST_CASE("Repaired VFX metadata replaces cached misses when its group is refreshed", "[battle][vfx]")
{
    ScopedVfxCatalogReset guard;
    bool repaired = false;
    setBattleVfxMetadataReader([&](std::string_view group) -> BattleVfxMetadata {
        if (!repaired) return {};
        if (group == BattleCommonVfxGroup) return {std::string(kSampleCommonJson), 415};
        return {std::string(kSampleWugongJson), 68};
    });
    CHECK_FALSE(battleWugongVfxProfile(241));
    CHECK(battleCommonVfxClip(BattleCommonVfx::DefaultWave).count == 0);
    repaired = true;
    CHECK_FALSE(battleWugongVfxProfile(241));
    invalidateBattleVfxGroup(battleVfxGroupPath(241));
    CHECK(battleWugongVfxProfile(241).has_value());
    CHECK(battleCommonVfxClip(BattleCommonVfx::DefaultWave).count == 0);
    invalidateBattleVfxGroup(BattleCommonVfxGroup);
    CHECK(battleCommonVfxClip(BattleCommonVfx::DefaultWave).count == 16);
}

TEST_CASE("Preloading maps martial arts to single packages and non-wugong cues to the shared common pack", "[battle][vfx]")
{
    std::set<std::string> groups;
    collectBattleVfxGroups(groups, -1);
    CHECK(groups.empty());

    collectBattleVfxGroups(groups, EFT_BLOCK);
    collectBattleVfxGroups(groups, EFT_HEAL);
    collectBattleVfxGroups(groups, EFT_AREA_FIRE);
    collectBattleVfxGroups(groups, EFT_RESCUE_COUNTER);
    collectBattleVfxGroups(groups, EFT_FIVE_WHEEL);
    collectBattleVfxGroups(groups, EFT_POISON_SPREAD);
    CHECK(groups == std::set<std::string>{std::string(BattleCommonVfxGroup)});

    groups.clear();
    collectBattleVfxGroups(groups, EFT_QI_PROJECTILE);
    collectBattleVfxGroups(groups, EFT_SHIELD_BLAST);
    collectBattleVfxGroups(groups, 390);
    CHECK(groups == std::set<std::string>{"battle_vfx/221", "battle_vfx/297", "battle_vfx/390"});
}

TEST_CASE("mapBattleWugongVisuals resolves HitSoundID at the GUI boundary", "[battle][vfx]")
{
    ChessGameContentData data;
    ChessMagicDefinition magic;
    magic.ID = 130;
    magic.Name = "寧式劍訣";
    magic.BattleVisualEffectID = 305;
    magic.HitSoundID = 35;
    data.magics.emplace(magic.ID, magic);
    ChessGameContent content(std::move(data));

    BattlePresentationFrame frame;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.skillId = 130;
    hit.visualEffectId = 305;
    hit.impactEffectSoundId = 305;
    frame.visualEvents.push_back(hit);

    mapBattleWugongVisuals(frame, content);
    CHECK(frame.visualEvents.front().visualEffectId == 305);
    CHECK(frame.visualEvents.front().impactEffectSoundId == 35);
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

TEST_CASE("A chain bolt carries its light into a single handoff then leaves a fading trace", "[battle][vfx]")
{
    BattleAttackEffect link;
    link.AttackForm = BattleAttackForm::Chain;
    link.TotalFrame = BattleChainTravelFrames + BattleConductionFadeFrames;
    link.VisualEffectId = EFT_GO_STONES;
    link.VisualAttackId = 2;
    link.TravelOrigin = {40, 50};
    link.TravelTarget = {230, 80};
    const BattleVfxProjector project = [](Pointf p, Pointf) {
        return BattleVfxProjection{{p.x, p.y * .5f - p.z}, 0, 1};
    };
    BattleSceneRenderMath::ConductionMesh mesh;
    link.Pos = link.TravelOrigin;
    CHECK(battleConductionPath(link).head == 0);
    link.ImpactPosition = link.TravelTarget;
    for (link.Frame = 1; link.Frame < link.TotalFrame; ++link.Frame)
    {
        CAPTURE(link.Frame);
        const float progress = std::min(1.f, float(link.Frame) / BattleChainTravelFrames);
        link.Pos = link.TravelOrigin + (link.TravelTarget - link.TravelOrigin) * progress;
        if (progress == 1) link.ImpactFrames = BattleImpactLightFrames - (link.Frame - BattleChainTravelFrames);
        const auto path = battleConductionPath(link);
        CHECK(path.tail < path.head);
        CHECK(std::abs(path.head - progress) < .001f);
        std::vector<BattleFogLight> lights;
        appendBattleAttackLights(lights, link, link.Pos);
        if (link.Frame < BattleChainTravelFrames + 3)
        {
            REQUIRE(lights.size() == 1);
            CHECK((lights.front().position - path.at(path.head)).norm() < .01f);
        }
        else
        {
            CHECK(lights.empty());
        }
        CHECK((path.tail > 0) == (link.Frame > BattleChainTravelFrames));
        REQUIRE(mesh.build(path, project, {12, 20}, {192, 40}, 28, 255));
        const auto tip = project(path.at(path.head), {})->anchor;
        const int anchor = mesh.Steps * 2;
        const auto a = mesh.destination[anchor], b = mesh.destination[anchor + 1];
        CHECK((Pointf{a.x + b.x, a.y + b.y} * .5f - tip).norm() < .01f);
        CHECK(mesh.source[anchor].x == 204);
        CHECK(mesh.source.back().x == 204);
        CHECK(mesh.source.back().y == 60);
        CHECK(std::abs(mesh.source.front().x - (12 + 192 * path.tail)) < .01f);
        CHECK(mesh.colors.front().a == 0);
        CHECK(mesh.colors[anchor].a == 255);
    }

    link.Frame = BattleChainTravelFrames;
    link.VisualAttackId++;
    link.ImpactFrames = BattleImpactLightFrames;
    link.HasLaunchPose = true;
    link.LaunchMuzzle = {68, 50};
    const auto instant = battleConductionPath(link);
    CHECK(instant.head == 1);
    CHECK(instant.from.x == link.LaunchMuzzle.x);
    CHECK(instant.from.z == BattleQiHeight);
    const BattleVfxProjector clipped = [](Pointf p, Pointf) -> std::optional<BattleVfxProjection> {
        if (p.x > 110 && p.x < 170) return {};
        return BattleVfxProjection{p};
    };
    REQUIRE(mesh.build(instant, project, {}, {192, 40}, 28, 255));
    CHECK(mesh.source.back().y == 0);
    CHECK_FALSE(mesh.build(instant, clipped, {}, {192, 40}, 28, 255));
    link.HasLaunchPose = false;
    link.ImpactPosition = link.TravelTarget = link.TravelOrigin;
    CHECK_FALSE(mesh.build(battleConductionPath(link), project, {}, {192, 40}, 28, 255));
}

TEST_CASE("Double speed preserves landed strokes on either spawn step without slowing combat cues", "[battle][vfx]")
{
    for (bool secondStepSpawn : {false, true})
    {
        CAPTURE(secondStepSpawn);
        BattleAttackEffect link;
        link.AttackForm = BattleAttackForm::Chain;
        link.TotalFrame = BattleConductionFadeFrames;
        link.ImpactFrames = BattleImpactLightFrames;
        BattleAttackEffect strike;
        strike.WugongPhase = BattleVfxPhase::Strike;
        strike.AttackForm = BattleAttackForm::Melee;
        strike.TotalFrame = BattleMeleeStrikeFrames;
        BattleAttackEffect flight;
        flight.TotalFrame = 24;
        std::deque effects{link, strike, flight};
        if (!secondStepSpawn) advanceBattlePresentationEffects(effects, true, true);
        int links{}, strikes{}, completeLinks{};
        for (int tick = 0; tick < 9; ++tick)
        {
            const int age = tick * 2 + !secondStepSpawn;
            CHECK(effects.back().Frame == age);
            for (const auto& e : effects)
            {
                if (e.AttackForm == BattleAttackForm::Chain)
                {
                    ++links;
                    completeLinks += e.Frame < 2;
                    CHECK(e.Frame == age);
                    CHECK(e.ImpactFrames == BattleImpactLightFrames - age);
                }
                if (e.WugongPhase == BattleVfxPhase::Strike)
                {
                    ++strikes;
                    if (age <= 4) CHECK(e.Frame == age);
                }
            }
            advanceBattlePresentationEffects(effects, true);
            advanceBattlePresentationEffects(effects, true, true);
        }
        CHECK(completeLinks == 1);
        CHECK(links == BattleConductionFadeFrames / 2);
        CHECK(strikes == 7);
        CHECK(effects.size() == 1);
    }
}

TEST_CASE("A long melee action has one short, pause-synchronous strike", "[battle][vfx]")
{
    BattleAttackEffect strike;
    strike.AttackForm = BattleAttackForm::Melee;
    strike.WugongPhase = BattleVfxPhase::Strike;
    strike.TotalFrame = 30;
    strike.Frame = BattleMeleeStrikeFrames - 1;
    std::deque effects{strike};
    advanceBattlePresentationEffects(effects, false);
    CHECK(battleAttackRenderAlpha(effects.front()) > 0);
    advanceBattlePresentationEffects(effects, true);
    REQUIRE(effects.size() == 1);
    CHECK(battleAttackRenderAlpha(effects.front()) == 0);
    std::vector<BattleFogLight> lights;
    appendBattleAttackLights(lights, effects.front(), {});
    CHECK(lights.empty());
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
    CHECK(vfx.sprites(0).back().clip == BattleCommonVfx::CueHeal);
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
    CHECK(sprites.back().clip == BattleCommonVfx::CueHeal);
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
