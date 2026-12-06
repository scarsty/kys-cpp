#include "battle/BattleCastSystem.h"
#include "battle/BattleCore.h"
#include "battle/BattleRuntimeUnitSpawn.h"
#include "BattleLogTestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>
#include <memory>
#include <type_traits>

using namespace KysChess::Battle;

namespace
{

constexpr int SceneTileWidth = 36;
constexpr double TestMinimumFacingNorm = 0.0001;
constexpr int TestActionRecoveryFrames = 4;
constexpr int TestDashMomentumFrames = 5;
constexpr int TestNormalCastMpDelta = 5;
constexpr int TestCooldownAfterCastPadding = 2;
constexpr int TestCooldownMaxSpeed = 150;
constexpr int TestMaximumSpeedCooldownReductionPct = 50;
constexpr int TestMeleeHitTotalFrame = 10;
constexpr int TestStrengthenedMeleeTotalFrame = 30;
constexpr double TestStrengthenedMeleeSelectDistanceDivisor = 2.0;
constexpr int TestStrengthenedMeleeStrengthPct = 200;
constexpr int TestStrengthenedMeleeOperationCountThreshold = 2;
constexpr int TestDashHitTotalFrame = 30;
constexpr double TestDashHitPositionSpacing = 2.0;
constexpr int TestDashHitFrameStep = 3;

BattleCastConfig testCastConfig()
{
    BattleCastConfig config;
    config.castFrames = { 25, 20, 25 };
    config.recoveryFrames = {
        TestActionRecoveryFrames,
        TestActionRecoveryFrames,
        TestDashMomentumFrames,
    };
    config.castFrameJitterRadius = 1;
    config.minimumCooldownAfterCastPadding = TestCooldownAfterCastPadding;
    config.meleeBaseAttackRateMilli = 400;
    config.nonMeleeBaseAttackRateMilli = 300;
    config.attackRateMilliPerStat = 4;
    config.dashBaseCooldownFrames = 45;
    config.minimumAttackSpeedFactorPct = 50;
    config.maximumAttackSpeedFactorPct = 300;
    config.normalCastMpDelta = TestNormalCastMpDelta;
    config.minimumFacingNorm = TestMinimumFacingNorm;
    config.meleeHitTotalFrame = TestMeleeHitTotalFrame;
    config.strengthenedMeleeTotalFrame = TestStrengthenedMeleeTotalFrame;
    config.strengthenedMeleeSelectDistanceDivisor = TestStrengthenedMeleeSelectDistanceDivisor;
    config.strengthenedMeleeStrengthPct = TestStrengthenedMeleeStrengthPct;
    config.dashHitTotalFrame = TestDashHitTotalFrame;
    config.strengthenedMeleeOperationCountThreshold = TestStrengthenedMeleeOperationCountThreshold;
    return config;
}

BattleCastSkillState skill(int id, int attackAreaType, double reach, bool forceRanged = false)
{
    BattleCastSkillState state;
    state.id = id;
    state.form = (attackAreaType == 0 && !forceRanged) ? BattleAttackForm::Melee : BattleAttackForm::Ranged;
    state.magicType = 1;
    state.reach = reach;
    state.selectDistance = 1;

    return state;
}

BattleActionSkillSeed actionSkillSeedFromCastSkill(const BattleCastSkillState& skill)
{
    BattleActionSkillSeed seed;
    seed.id = skill.id;
    seed.name = skill.name;
    seed.soundId = skill.soundId;
    seed.hurtType = skill.hurtType;
    seed.attackForm = skill.form;
    seed.magicType = skill.magicType;
    seed.visualEffectId = skill.visualEffectId;
    seed.selectDistance = skill.selectDistance;
    seed.actProperty = skill.actProperty;
    seed.magicPower = skill.magicPower;
    return seed;
}

BattleCastInput basicInput()
{
    BattleCastInput input;
    input.config = testCastConfig();
    input.geometry.meleeAttackEffectOffset = SceneTileWidth * 2.0;
    input.geometry.projectileSpeed = SceneTileWidth / 3.0;
    input.geometry.projectileSpawnOffset = SceneTileWidth * 2.0;
    input.geometry.projectileBaseTravel = SceneTileWidth * 5.0;
    input.geometry.projectileTravelPerSelectDistance = SceneTileWidth;
    input.geometry.dashHitPositionSpacing = TestDashHitPositionSpacing;
    input.geometry.dashHitFrameStep = TestDashHitFrameStep;
    input.unit.id = 1;
    input.unit.position = { 10.0f, 20.0f, 0.0f };
    input.unit.facing = { 1.0f, 0.0f, 0.0f };
    input.unit.mp = 30;
    input.unit.maxMp = 100;
    input.unit.meleeAttackReach = 137.5;
    input.unit.speed = 0;
    input.targetUnitId = 2;
    input.targetPosition = { 82.0f, 20.0f, 0.0f };
    input.targetDistance = 100.0;
    input.normalSkill = skill(101, 0, 137.5);
    input.ultimateSkill = skill(201, 1, 400.0);
    input.normalSkill.name = "普通招式";
    input.normalSkill.visualEffectId = 31;
    input.ultimateSkill.name = "絕招";
    input.ultimateSkill.visualEffectId = 41;
    return input;
}

BattleRuntimeUnit runtimeUnit(int id, int team, const BattleCastUnitState& castUnit)
{
    BattleRuntimeUnit unit;
    unit.id = id;
    unit.team = team;
    unit.alive = true;
    unit.vitals = { 100, 100, castUnit.mp, castUnit.maxMp };
    unit.stats.speed = castUnit.speed;
    unit.motion.position = castUnit.position;
    unit.motion.facing = castUnit.facing;
    unit.reach = castUnit.meleeAttackReach;
    return unit;
}

void configureRuntimeActionPlan(BattleRuntimeState& state, const BattleCastInput& input)
{
    BattleMovementGeometry movementGeometry;
    movementGeometry.tileWidth = SceneTileWidth;
    movementGeometry.meleeAttackEffectOffset = SceneTileWidth * 2.0;
    movementGeometry.meleeAttackHitRadius = SceneTileWidth * 2.0;
    movementGeometry.dashFrames = TestDashMomentumFrames;
    movementGeometry.dashCooldownFrames = 18;
    movementGeometry.maxRangedReach = 400.0;
    state.movement.config = BattleGeometry(movementGeometry).movementConfig();
    state.movement.config.meleeAttackReach = input.unit.meleeAttackReach;

    state.action.castConfig = input.config;
    state.action.castGeometry = input.geometry;
    state.attacks.hitRadius = SceneTileWidth * 2.0;
    state.attacks.minimumVectorNorm = TestMinimumFacingNorm;
    state.attacks.nextAttackId = 1;
    state.attacks.bounceSpawnDistance = SceneTileWidth;
    state.attacks.defaultProjectileSpeed = SceneTileWidth / 3.0;

    BattleActionPlanSeed seed;
    seed.hasEquippedSkill = input.unit.hasEquippedSkill;
    seed.normalSkill = actionSkillSeedFromCastSkill(input.normalSkill);
    seed.ultimateSkill = actionSkillSeedFromCastSkill(input.ultimateSkill);
    state.units.require(input.unit.id).setActionPlan(std::move(seed));
}

void checkPoint(const Pointf& actual, const Pointf& expected)
{
    CHECK(actual.x == Catch::Approx(expected.x));
    CHECK(actual.y == Catch::Approx(expected.y));
    CHECK(actual.z == Catch::Approx(expected.z));
}

void checkDecisionEquals(const BattleCastDecision& lhs, const BattleCastDecision& rhs)
{
    CHECK(lhs.canCast == rhs.canCast);
    CHECK(lhs.ultimate == rhs.ultimate);
    CHECK(lhs.equipSkill == rhs.equipSkill);
    CHECK(lhs.announceUltimate == rhs.announceUltimate);
    CHECK(lhs.unitId == rhs.unitId);
    CHECK(lhs.targetUnitId == rhs.targetUnitId);
    CHECK(lhs.skillId == rhs.skillId);
    CHECK(lhs.operationType == rhs.operationType);
    CHECK(lhs.reason == rhs.reason);
}

void checkSpawnRequestEquals(const BattleAttackSpawnRequest& lhs, const BattleAttackSpawnRequest& rhs)
{
    CHECK(lhs.initial.attackSourceUnitId == rhs.initial.attackSourceUnitId);
    CHECK(lhs.initial.skillId == rhs.initial.skillId);
    CHECK(lhs.initial.operationType == rhs.initial.operationType);
    CHECK(lhs.initial.visualEffectId == rhs.initial.visualEffectId);
    CHECK(lhs.initial.preferredTargetUnitId == rhs.initial.preferredTargetUnitId);
    checkPoint(lhs.initial.position, rhs.initial.position);
    checkPoint(lhs.initial.velocity, rhs.initial.velocity);
    CHECK(lhs.initial.totalFrame == rhs.initial.totalFrame);
    CHECK(lhs.initial.through == rhs.initial.through);
    CHECK(lhs.initial.track == rhs.initial.track);
    CHECK(lhs.initial.requirePreferredTarget == rhs.initial.requirePreferredTarget);
    CHECK(lhs.initial.executeContact == rhs.initial.executeContact);
    CHECK(lhs.provenance.sharedHitGroupId == rhs.provenance.sharedHitGroupId);
    CHECK(lhs.initial.bounces == rhs.initial.bounces);
    CHECK(lhs.initial.bounceRange == rhs.initial.bounceRange);
    CHECK(lhs.initial.bounceChancePct == rhs.initial.bounceChancePct);
    CHECK(lhs.initial.bounceRollPct == rhs.initial.bounceRollPct);
    CHECK(lhs.provenance.cast.ultimate == rhs.provenance.cast.ultimate);
    CHECK(lhs.initialFrame == rhs.initialFrame);
    CHECK(lhs.initial.castSubrequestKind == rhs.initial.castSubrequestKind);
    CHECK(lhs.initial.strengthPct == rhs.initial.strengthPct);
}

void checkGameplayEventEquals(const BattleGameplayEvent& lhs, const BattleGameplayEvent& rhs)
{
    CHECK(lhs.type == rhs.type);
    CHECK(lhs.frame == rhs.frame);
    CHECK(lhs.sourceUnitId == rhs.sourceUnitId);
    CHECK(lhs.targetUnitId == rhs.targetUnitId);
    CHECK(lhs.amount == rhs.amount);
    CHECK(lhs.effectId == rhs.effectId);
    CHECK(lhs.skillId == rhs.skillId);
    CHECK(lhs.statusId == rhs.statusId);
    CHECK(lhs.resourceId == rhs.resourceId);
    checkPoint(lhs.position, rhs.position);
    CHECK(lhs.text == rhs.text);
}

void checkVisualEventEquals(const BattleVisualEvent& lhs, const BattleVisualEvent& rhs)
{
    CHECK(lhs.type == rhs.type);
    CHECK(lhs.frame == rhs.frame);
    CHECK(lhs.sourceUnitId == rhs.sourceUnitId);
    CHECK(lhs.targetUnitId == rhs.targetUnitId);
    CHECK(lhs.amount == rhs.amount);
    CHECK(lhs.durationFrames == rhs.durationFrames);
    CHECK(lhs.effectId == rhs.effectId);
    CHECK(lhs.textSize == rhs.textSize);
    CHECK(lhs.textMotionType == rhs.textMotionType);
    CHECK(lhs.text == rhs.text);
    CHECK(lhs.skillName == rhs.skillName);
    CHECK(BattleLogTest::joinSegments(lhs.segments) == BattleLogTest::joinSegments(rhs.segments));
    CHECK(lhs.color.r == rhs.color.r);
    CHECK(lhs.color.g == rhs.color.g);
    CHECK(lhs.color.b == rhs.color.b);
    CHECK(lhs.color.a == rhs.color.a);
    checkPoint(lhs.position, rhs.position);
    CHECK(lhs.visualEffectId == rhs.visualEffectId);
    checkPoint(lhs.velocity, rhs.velocity);
    CHECK(lhs.operationKind == rhs.operationKind);
}

void checkLogEventEquals(const BattleLogEvent& lhs, const BattleLogEvent& rhs)
{
    CHECK(lhs.type == rhs.type);
    CHECK(lhs.frame == rhs.frame);
    CHECK(lhs.sourceUnitId == rhs.sourceUnitId);
    CHECK(lhs.targetUnitId == rhs.targetUnitId);
    CHECK(lhs.amount == rhs.amount);
    CHECK(lhs.category == rhs.category);
    CHECK(BattleLogTest::joinSegments(lhs.segments) == BattleLogTest::joinSegments(rhs.segments));
    CHECK(lhs.skillName == rhs.skillName);
    CHECK(lhs.skillId == rhs.skillId);
    CHECK(lhs.statusId == rhs.statusId);
    CHECK(lhs.resourceId == rhs.resourceId);
}

void checkResultEquals(const BattleCastResult& lhs, const BattleCastResult& rhs)
{
    checkDecisionEquals(lhs.decision, rhs.decision);
    CHECK(lhs.cooldownDelta == rhs.cooldownDelta);
    CHECK(lhs.mpDelta == rhs.mpDelta);
    CHECK(lhs.animation.castFrame == rhs.animation.castFrame);
    CHECK(lhs.animation.cooldownFrames == rhs.animation.cooldownFrames);
    CHECK(lhs.animation.recoveryFrames == rhs.animation.recoveryFrames);

    REQUIRE(lhs.attackSpawnRequests.size() == rhs.attackSpawnRequests.size());
    for (size_t i = 0; i < lhs.attackSpawnRequests.size(); ++i)
    {
        checkSpawnRequestEquals(lhs.attackSpawnRequests[i], rhs.attackSpawnRequests[i]);
    }

    REQUIRE(lhs.gameplayEvents.size() == rhs.gameplayEvents.size());
    for (size_t i = 0; i < lhs.gameplayEvents.size(); ++i)
    {
        checkGameplayEventEquals(lhs.gameplayEvents[i], rhs.gameplayEvents[i]);
    }

    REQUIRE(lhs.logEvents.size() == rhs.logEvents.size());
    for (size_t i = 0; i < lhs.logEvents.size(); ++i)
    {
        checkLogEventEquals(lhs.logEvents[i], rhs.logEvents[i]);
    }

    checkPoint(lhs.postDashRetreatVelocity, rhs.postDashRetreatVelocity);
    CHECK(lhs.postDashRetreatFrames == rhs.postDashRetreatFrames);

    REQUIRE(lhs.visualEvents.size() == rhs.visualEvents.size());
    for (size_t i = 0; i < lhs.visualEvents.size(); ++i)
    {
        checkVisualEventEquals(lhs.visualEvents[i], rhs.visualEvents[i]);
    }
}

}  // namespace

TEST_CASE("BattleCastSystem_UltimateCastsOnlyAtMaxMp", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp - 1;

    auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK_FALSE(result.decision.ultimate);
    CHECK(result.decision.skillId == 101);
    CHECK(result.decision.operationType == BattleOperationType::Melee);

    input.unit.mp = input.unit.maxMp;
    result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK(result.decision.ultimate);
    CHECK(result.decision.skillId == 201);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCastSystem_CooldownUsesSelectedSkillActProperty", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.normalSkill = skill(118, 0, 137.5);
    input.normalSkill.actProperty = 0;
    input.ultimateSkill = skill(218, 1, 400.0);
    input.ultimateSkill.actProperty = 80;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().plan(input);

    REQUIRE(result.decision.canCast);
    REQUIRE(result.decision.ultimate);
    CHECK(result.cooldownDelta == 97);
}

TEST_CASE("BattleCastSystem_RuntimeCastPlanningUsesConfiguredCdrEffect", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.id = 0;
    input.unit.mp = 20;
    input.unit.maxMp = 100;
    input.unit.hasEquippedSkill = true;
    input.normalSkill = skill(120, 0, 137.5);
    input.ultimateSkill = skill(220, 1, 400.0);
    input.targetUnitId = 1;
    input.targetDistance = 100.0;

    BattleRuntimeState state;
    state.gridTransform.tileWidth = 50;
    appendRuntimeUnit(state, makeRuntimeUnitSpawn(runtimeUnit(0, 0, input.unit)));
    state.effectCommands.attributeModifiers.push_back({
        .sequence = 1,
        .binding = {
            .kind = KysChess::EffectSourceKind::Combo,
            .sourceId = 1,
            .ownerUnitId = 0,
            .sourceTeam = 0,
        },
        .ruleId = KysChess::EffectRuleId{ 1 },
        .targetUnitId = 0,
        .attribute = KysChess::BattleAttribute::AttackSpeed,
        .operation = KysChess::AttributeOperation::PercentagePointAdd,
        .amount = 20,
    });

    auto target = runtimeUnit(1, 1, input.unit);
    target.motion.position = input.targetPosition;
    appendRuntimeUnit(state, makeRuntimeUnitSpawn(target));
    configureRuntimeActionPlan(state, input);

    auto result = BattleFrameRunner().runFrame(state);

    REQUIRE((state.units.require(0).pendingCast() != nullptr));
    CHECK(state.units.requireCore(0).animation.cooldown == 125);
    CHECK(state.units.requireCore(0).animation.cooldownMax == 125);
    CHECK(result.gameplayEvents.front().type == BattleGameplayEventType::CastStarted);
}

TEST_CASE("BattleCastSystem_NormalSkillRemainsBehaviorCompatibleWhenUltimateUnavailable", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = 0;
    input.targetDistance = 300.0;
    input.normalSkill = skill(102, 1, 400.0);
    input.ultimateSkill = skill(202, 1, 400.0);

    auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK_FALSE(result.decision.ultimate);
    CHECK(result.decision.skillId == 102);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCastSystem_MeleeNormalAttackMayPairWithRangedUltimate", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.targetDistance = 300.0;
    input.normalSkill = skill(103, 0, 137.5);
    input.ultimateSkill = skill(203, 1, 400.0);

    auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK(result.decision.ultimate);
    CHECK(result.decision.skillId == 203);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCastSystem_DoesNotRewriteNormalAttackRangeFromUltimate", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp - 1;
    input.targetDistance = 300.0;
    input.normalSkill = skill(104, 0, 137.5);
    input.ultimateSkill = skill(204, 1, 400.0);

    auto result = BattleCastPlanner().plan(input);
    CHECK_FALSE(result.decision.canCast);
    CHECK_FALSE(result.decision.ultimate);
    CHECK(result.decision.skillId == 104);
    CHECK(result.decision.operationType == BattleOperationType::None);
}

TEST_CASE("BattleCastSystem_BlocksCastWhenUnitIsNotAttackReady", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.canStartAttack = false;
    input.targetDistance = 100.0;
    input.normalSkill = skill(105, 0, 137.5);

    auto result = BattleCastPlanner().plan(input);
    CHECK_FALSE(result.decision.canCast);
    CHECK(result.decision.reason == BattleCastBlockReason::AttackNotReady);
    CHECK(result.decision.skillId == 105);
    CHECK(result.decision.operationType == BattleOperationType::None);
}

TEST_CASE("BattleCastSystem_BlocksCastWhileDeadFrozenStunnedOrWithoutTarget", "[battle][cast]")
{
    auto assertNoCast = [](BattleCastInput input, BattleCastBlockReason reason) {
        auto result = BattleCastPlanner().plan(input);
        CHECK_FALSE(result.decision.canCast);
        CHECK(result.decision.reason == reason);
    };

    auto input = basicInput();
    input.unit.alive = false;
    assertNoCast(input, BattleCastBlockReason::Dead);

    input = basicInput();
    input.unit.frozen = true;
    assertNoCast(input, BattleCastBlockReason::Frozen);

    input = basicInput();
    input.unit.stunned = true;
    assertNoCast(input, BattleCastBlockReason::Stunned);

    input = basicInput();
    input.targetUnitId = -1;
    assertNoCast(input, BattleCastBlockReason::NoTarget);
}

TEST_CASE("BattleCastSystem_CommittedCastReturnsResourceDeltasTimingAndEvents", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = 20;
    input.unit.maxMp = 100;
    input.normalSkill = skill(106, 0, 137.5);
    input.normalSkill.name = "野球拳";
    input.normalSkill.visualEffectId = 77;

    auto result = BattleCastPlanner().plan(input);

    REQUIRE(result.decision.canCast);
    CHECK(result.cooldownDelta == 150);
    CHECK(result.mpDelta == 5);
    CHECK(result.animation.castFrame == 25);
    CHECK(result.animation.cooldownFrames == 150);
    REQUIRE(result.gameplayEvents.size() == 1);
    CHECK(result.gameplayEvents[0].type == BattleGameplayEventType::CastStarted);
    CHECK(result.gameplayEvents[0].sourceUnitId == 1);
    CHECK(result.gameplayEvents[0].targetUnitId == 2);
    CHECK(result.gameplayEvents[0].skillId == 106);
    REQUIRE(result.logEvents.size() == 1);
    CHECK(result.logEvents[0].type == BattleLogEventType::Status);
    CHECK(result.logEvents[0].sourceUnitId == 1);
    CHECK(result.logEvents[0].targetUnitId == 2);
    CHECK(result.logEvents[0].category == BattleLogCategory::Cast);
    CHECK(BattleLogTest::textOf(result.logEvents[0]) == "施放野球拳");
    CHECK(result.logEvents[0].skillName == "野球拳");
    CHECK(result.logEvents[0].skillId == 106);
    REQUIRE(result.visualEvents.size() == 1);
    CHECK(result.visualEvents[0].type == BattleVisualEventType::RoleEffect);
    CHECK(result.visualEvents[0].targetUnitId == 1);
    CHECK(result.visualEvents[0].effectId == 77);
    CHECK(result.visualEvents[0].skillId == 106);
    CHECK(result.visualEvents[0].sourceUnitId == 1);
    CHECK(result.visualEvents[0].velocity.norm() == Catch::Approx(1.0f));
}

TEST_CASE("BattleCastSystem_UltimateCastEmitsHighlightedFloatingText", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().plan(input);

    REQUIRE(result.decision.canCast);
    REQUIRE(result.decision.ultimate);
    REQUIRE(result.decision.announceUltimate);
    REQUIRE(result.visualEvents.size() == 2);
    CHECK(result.visualEvents[0].type == BattleVisualEventType::FloatingText);
    CHECK(result.visualEvents[0].targetUnitId == 1);
    CHECK(result.visualEvents[0].text == "絕招");
    CHECK(result.visualEvents[0].textSize == 36);
    CHECK(result.visualEvents[0].color.r == 255);
    CHECK(result.visualEvents[0].color.g == 215);
    CHECK(result.visualEvents[0].color.b == 0);
    CHECK(result.visualEvents[0].color.a == 255);
    CHECK(result.visualEvents[1].type == BattleVisualEventType::RoleEffect);
    CHECK(result.visualEvents[1].targetUnitId == 1);
    CHECK(result.visualEvents[1].effectId == 41);
    CHECK(result.visualEvents[1].skillId == input.ultimateSkill.id);
}

TEST_CASE("BattleCastSystem_CommitSelectedCastUsesExplicitOperationType", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(118, 0, 400.0);
    input.normalSkill.visualEffectId = 33;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.decision.canCast);
    CHECK(result.decision.skillId == 118);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    CHECK(result.attackSpawnRequests[0].initial.operationType == BattleOperationType::RangedProjectile);
    CHECK(result.attackSpawnRequests[0].initial.visualEffectId == 33);
}

TEST_CASE("BattleCastSystem_CommittedCastOnlyRequiresSelectedOperationConfig", "[battle][cast]")
{
    auto input = basicInput();
    const auto fullConfig = input.config;
    const int rangedIdx = battleOperationIndex(BattleOperationType::RangedProjectile);
    input.config = {};
    input.config.castFrames[rangedIdx] = fullConfig.castFrames[rangedIdx];
    input.config.recoveryFrames[rangedIdx] = fullConfig.recoveryFrames[rangedIdx];
    input.config.castFrameJitterRadius = fullConfig.castFrameJitterRadius;
    input.config.minimumCooldownAfterCastPadding = fullConfig.minimumCooldownAfterCastPadding;
    input.config.meleeBaseAttackRateMilli = fullConfig.meleeBaseAttackRateMilli;
    input.config.nonMeleeBaseAttackRateMilli = fullConfig.nonMeleeBaseAttackRateMilli;
    input.config.attackRateMilliPerStat = fullConfig.attackRateMilliPerStat;
    input.config.dashBaseCooldownFrames = fullConfig.dashBaseCooldownFrames;
    input.config.minimumAttackSpeedFactorPct = fullConfig.minimumAttackSpeedFactorPct;
    input.config.maximumAttackSpeedFactorPct = fullConfig.maximumAttackSpeedFactorPct;
    input.config.normalCastMpDelta = fullConfig.normalCastMpDelta;
    input.config.minimumFacingNorm = fullConfig.minimumFacingNorm;
    input.normalSkill = skill(119, 0, 400.0, true);
    input.normalSkill.visualEffectId = 33;
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
    CHECK(result.animation.castFrame == fullConfig.castFrames[rangedIdx]);
    CHECK(result.animation.cooldownFrames == battleActionCooldownFrames(
        fullConfig, BattleOperationType::RangedProjectile, 0, 0, 0));
    CHECK(result.animation.recoveryFrames == fullConfig.recoveryFrames[rangedIdx]);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    CHECK(result.attackSpawnRequests[0].initial.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCastSystem_CommittedCastReturnsAttackSpawnRequest", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(107, 0, 400.0, true);
    input.normalSkill.visualEffectId = 88;
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.decision.canCast);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& request = result.attackSpawnRequests[0];
    CHECK(request.initial.attackSourceUnitId == 1);
    CHECK(request.initial.skillId == 107);
    CHECK(request.initial.operationType == BattleOperationType::RangedProjectile);
    CHECK(request.initial.visualEffectId == 88);
    CHECK(request.initial.preferredTargetUnitId == -1);
    CHECK_FALSE(request.initial.requirePreferredTarget);
    CHECK(request.initial.position.x == Catch::Approx(82.0f));
    CHECK(request.initial.position.y == Catch::Approx(20.0f));
    CHECK(request.initial.velocity.x > 0.0f);
    CHECK(request.initial.velocity.y == Catch::Approx(0.0f));
    CHECK(request.initial.totalFrame == 24);
    CHECK(request.initial.through);
    CHECK_FALSE(result.decision.ultimate);
}

TEST_CASE("BattleCastSystem_WaveRulesApplyOnlyToRangedOperations", "[battle][cast][wave]")
{
    auto input = basicInput();
    input.normalSkill.selectDistance = 6;
    for (const auto style : {BattleAttackForm::Fan, BattleAttackForm::Ring})
    {
        input.normalSkill.form = style;
        const auto ranged = BattleCastPlanner().commitSelectedCast(input, false, BattleOperationType::RangedProjectile);
        REQUIRE(ranged.attackSpawnRequests.size() == 1);
        const auto& wave = ranged.attackSpawnRequests.front().initial;
        CHECK(wave.delivery == BattleAttackDelivery::effect());
        CHECK(wave.attackForm == style);
        CHECK_FALSE(wave.track);
        CHECK(wave.through);
        CHECK(wave.bounces == BattleAttackBounceCounts{});
        if (style == BattleAttackForm::Ring)
            CHECK((wave.position - input.unit.position).norm() == Catch::Approx(0));

        const auto melee = BattleCastPlanner().commitSelectedCast(input, false, BattleOperationType::Melee);
        REQUIRE(melee.attackSpawnRequests.size() == 1);
        CHECK(melee.attackSpawnRequests.front().initial.delivery == BattleAttackDelivery::contact());
        CHECK(melee.attackSpawnRequests.front().initial.attackForm == BattleAttackForm::Melee);
    }
}

TEST_CASE("Conduction uses skill configuration and preserves stationary melee", "[battle][cast][conduction]")
{
    auto input = basicInput();
    input.normalSkill.form = BattleAttackForm::Chain;
    input.attackTags.chain.normalBounces = 3;
    input.attackTags.chain.bounceRangePixels = 175;
    input.attackTags.chain.normalFalloffPct = 20;
    const auto ranged = BattleCastPlanner().commitSelectedCast(input, false, BattleOperationType::RangedProjectile);
    REQUIRE(ranged.attackSpawnRequests.size() == 1);
    const auto& payload = ranged.attackSpawnRequests.front().initial;
    CHECK(payload.bounces == BattleAttackBounceCounts{ 3, 0 });
    CHECK(payload.bounceRange == 175);
    CHECK(payload.bounceDamageReductionPerBouncePct == 20);
    CHECK(payload.bounceDamageReductionPct == 0);
    CHECK(payload.preferredTargetUnitId == input.targetUnitId);
    const auto melee = BattleCastPlanner().commitSelectedCast(input, false, BattleOperationType::Melee);
    CHECK(melee.attackSpawnRequests.front().initial.delivery == BattleAttackDelivery::contact());
    CHECK(melee.attackSpawnRequests.front().initial.bounces == BattleAttackBounceCounts{});
}

TEST_CASE("BattleCastSystem_MeleeSpawnUsesConfiguredOriginAndFrameCount", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(109, 0, 137.5);

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::Melee);

    REQUIRE(result.decision.operationType == BattleOperationType::Melee);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& request = result.attackSpawnRequests[0];
    CHECK(request.initial.position.x == Catch::Approx(82.0f));
    CHECK(request.initial.position.y == Catch::Approx(20.0f));
    CHECK(request.initial.velocity.x == Catch::Approx(0.0f));
    CHECK(request.initial.velocity.y == Catch::Approx(0.0f));
    CHECK(request.initial.totalFrame == 10);
    CHECK_FALSE(request.initial.track);
    CHECK_FALSE(request.initial.through);
    CHECK(request.initial.castSubrequestKind == BattleAttackCastSubrequestKind::SkillHit);
    CHECK(request.initialFrame == 0);
    CHECK(request.initial.strengthPct == 100);
}

TEST_CASE("BattleCastSystem_StrengthenedMeleeSpawnUsesTrackingProjectileShape", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.operationCount = 2;
    input.normalSkill = skill(112, 0, 137.5);
    input.normalSkill.selectDistance = 6;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::Melee);

    REQUIRE(result.decision.operationType == BattleOperationType::Melee);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& request = result.attackSpawnRequests[0];
    CHECK(request.initial.totalFrame == 30);
    CHECK(request.initial.track);
    CHECK(request.initial.velocity.x == Catch::Approx(3.0f));
    CHECK(request.initial.velocity.y == Catch::Approx(0.0f));
    CHECK(request.initial.strengthPct == 200);
    CHECK(request.initial.castSubrequestKind == BattleAttackCastSubrequestKind::SkillHit);
}

TEST_CASE("The delivered attack determines the ultimate bonus after range conversion", "[battle][cast]")
{
    using enum BattleAttackForm;
    auto input = basicInput();
    input.ultimateSkill.selectDistance = 4;
    input.unit.mp = input.unit.maxMp;
    const auto cast = [&](BattleOperationType operation, BattleAttackForm style, bool ultimate) {
        input.ultimateSkill.form = style;
        auto result = BattleCastPlanner().commitSelectedCast(input, input.ultimateSkill, ultimate, operation);
        REQUIRE(result.attackSpawnRequests.size() == 1);
        return result.attackSpawnRequests.front().initial;
    };
    {
        const auto operation = BattleOperationType::RangedProjectile;
        const auto fan = cast(operation, Fan, true);
        CHECK(fan.damageKind == KysChess::BattleDamageKind::Skill);
        CHECK(fan.totalFrame == 36);
        CHECK(cast(operation, Fan, false).totalFrame == 24);
        CHECK_FALSE(fan.track);
        CHECK(fan.additionalHitStrengthPcts.empty());
        const auto ring = cast(operation, Ring, true);
        CHECK(ring.totalFrame == 24);
        CHECK(ring.strengthPct == 130);
        CHECK(ring.additionalHitStrengthPcts.empty());
        const auto normalRing = cast(operation, Ring, false);
        CHECK(normalRing.strengthPct == 100);
        CHECK(ring.velocity.norm() == Catch::Approx(input.geometry.projectileSpeed));
        CHECK(normalRing.totalFrame == ring.totalFrame);
        CHECK(normalRing.velocity.norm() == Catch::Approx(0.8 * input.geometry.projectileSpeed));
        const auto chain = cast(operation, Chain, true);
        const auto ordinaryChain = cast(operation, Chain, false);
        CHECK(chain.bounces.native == ordinaryChain.bounces.native + 1);
        CHECK(ordinaryChain.bounceDamageReductionPerBouncePct == 25);
        CHECK(chain.bounceDamageReductionPerBouncePct == 15);
        CHECK(chain.additionalHitStrengthPcts.empty());
    }
    const auto rangedUlt = cast(BattleOperationType::RangedProjectile, Ranged, true);
    CHECK(rangedUlt.through);
    CHECK(rangedUlt.additionalHitStrengthPcts == std::vector<int>{35, 35, 35});
    CHECK(cast(BattleOperationType::RangedProjectile, Ring, true).additionalHitStrengthPcts.empty());
    const auto melee = cast(BattleOperationType::Melee, Chain, true);
    CHECK(melee.sharedMeleeSplashCount == 1);
    CHECK(melee.bounces == BattleAttackBounceCounts{});
}

TEST_CASE("BattleCastSystem_UltimateMeleeKeepsOneContactAndSharedSplashBudget", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.ultimateSkill = skill(113, 0, 137.5);
    input.ultimateSkill.selectDistance = 6;
    input.ultimateSkill.extraProjectileCount = 2;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        true,
        BattleOperationType::Melee);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests.front().initial;
    CHECK(main.delivery == BattleAttackDelivery::contact());
    CHECK(main.strengthPct == 200);
    CHECK(main.sharedMeleeSplashCount == 3);
    CHECK(main.additionalHitStrengthPcts.empty());
}

TEST_CASE("A heavy ranged normal fires straight for its distance-based lifetime", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(110, 3, 180.0);
    input.targetDistance = 150.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.decision.operationType == BattleOperationType::RangedProjectile);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& request = result.attackSpawnRequests[0];
    CHECK(request.initial.position.x == Catch::Approx(82.0f));
    CHECK(request.initial.velocity.x == Catch::Approx(12.0f));
    CHECK(request.initial.velocity.y == Catch::Approx(0.0f));
    CHECK(request.initial.totalFrame == 15);
    CHECK_FALSE(request.initial.track);
    CHECK(request.initial.preferredTargetUnitId == -1);
    CHECK(request.initial.through);
    CHECK(request.initial.castSubrequestKind == BattleAttackCastSubrequestKind::SkillHit);
}

TEST_CASE("BattleCastSystem_RangedExtraProjectilesBecomeContactHits", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(115, 0, 400.0, true);
    input.normalSkill.selectDistance = 4;
    input.normalSkill.extraProjectileCount = 2;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests.front().initial;
    CHECK(main.delivery == BattleAttackDelivery::projectile());
    CHECK(main.strengthPct == 100);
    CHECK(main.additionalHitStrengthPcts == std::vector<int>{100, 100});
    CHECK(main.totalFrame == 24);
}

TEST_CASE("BattleCastSystem_RangedHitsStayOnOneProjectile", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.ultimateSkill = skill(230, 1, 400.0);
    input.ultimateSkill.selectDistance = 4;
    input.ultimateSkill.extraProjectileCount = 2;
    input.targetUnitId = 2;
    input.targetPosition = { 82.0f, 20.0f, 0.0f };
    input.targetDistance = 72.0;
    input.projectileSpreadTargets = {
        { 2, { 82.0f, 20.0f, 0.0f } },
        { 3, { 82.0f, 56.0f, 0.0f } },
        { 4, { 82.0f, -16.0f, 0.0f } },
    };

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        true,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    CHECK(result.attackSpawnRequests.front().initial.additionalHitStrengthPcts
        == std::vector<int>{100, 100, 35, 35, 35});
    CHECK(result.attackSpawnRequests.front().initial.preferredTargetUnitId == -1);
}

TEST_CASE("BattleCastSystem_AlternateTargetsDoNotAddFlyingProjectiles", "[battle][cast][determinism]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.ultimateSkill = skill(230, 1, 400.0);
    input.ultimateSkill.selectDistance = 4;
    input.ultimateSkill.extraProjectileCount = 2;
    input.targetUnitId = 2;
    input.targetPosition = { 82.0f, 20.0f, 0.0f };
    input.targetDistance = 72.0;
    input.projectileSpreadTargets = {
        { 9, { 82.0f, 56.0f, 0.0f } },
        { 4, { 82.0f, 56.0f, 0.0f } },
    };

    const auto result = BattleCastPlanner().commitSelectedCast(
        input,
        true,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    CHECK(result.attackSpawnRequests.front().initial.additionalHitStrengthPcts
        == std::vector<int>{100, 100, 35, 35, 35});
    CHECK(result.attackSpawnRequests.front().initial.preferredTargetUnitId == -1);
}

TEST_CASE("BattleCastSystem_RangedAreaCastKeepsSideHitStrengths", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(120, 1, 400.0);
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests.front();
    CHECK(main.provenance.mainProjectile);
    CHECK(main.initial.through);
    CHECK(main.initial.additionalHitStrengthPcts.empty());
    CHECK(main.initial.preferredTargetUnitId == -1);
}

TEST_CASE("BattleCastSystem_RangedSpeedShortensFlightWithoutExtendingTravel", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(121, 1, 400.0);
    input.normalSkill.selectDistance = 4;
    input.normalSkill.projectileSpeedMultiplierPct = 200;
    input.targetDistance = 300.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.decision.operationType == BattleOperationType::RangedProjectile);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests[0].initial;
    CHECK(main.velocity.norm() == Catch::Approx(24.0f));
    CHECK(main.totalFrame == 12);
    CHECK(main.velocity.norm() * main.totalFrame == Catch::Approx(288.0f));
    CHECK(result.attackSpawnRequests.front().initial.additionalHitStrengthPcts.empty());
}

TEST_CASE("A heavy ranged ultimate fires straight with the ranged contact hits", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.ultimateSkill = skill(220, 3, 400.0);
    input.ultimateSkill.selectDistance = 4;
    input.targetDistance = 180.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        true,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests.front();
    CHECK(main.provenance.mainProjectile);
    CHECK_FALSE(main.initial.track);
    CHECK(main.initial.preferredTargetUnitId == -1);
    CHECK(main.initial.additionalHitStrengthPcts == std::vector<int>{35, 35, 35});
    CHECK(main.initial.totalFrame == 24);
}

TEST_CASE("A heavy ranged ultimate stays on one firing line with multiple targets nearby", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.mp = input.unit.maxMp;
    input.ultimateSkill = skill(231, 3, 400.0);
    input.ultimateSkill.selectDistance = 4;
    input.targetUnitId = 2;
    input.targetPosition = { 82.0f, 20.0f, 0.0f };
    input.targetDistance = 72.0;
    input.projectileSpreadTargets = {
        { 2, { 82.0f, 20.0f, 0.0f } },
        { 3, { 86.0f, 54.0f, 0.0f } },
    };

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        true,
        BattleOperationType::RangedProjectile);

    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& main = result.attackSpawnRequests.front();
    CHECK(main.provenance.mainProjectile);
    CHECK_FALSE(main.initial.track);
    CHECK(main.initial.additionalHitStrengthPcts == std::vector<int>{35, 35, 35});
    CHECK(main.initial.totalFrame == 24);
}

TEST_CASE("BattleCastSystem_ProjectileCastsUseExplicitProjectileSpawnOffset", "[battle][cast]")
{
    auto input = basicInput();
    input.geometry.meleeAttackEffectOffset = 72.0;
    input.geometry.projectileSpawnOffset = 108.0;

    input.normalSkill = skill(116, 3, 180.0);
    input.targetDistance = 150.0;

    auto heavyResult = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(heavyResult.decision.operationType == BattleOperationType::RangedProjectile);
    REQUIRE(heavyResult.attackSpawnRequests.size() == 1);
    CHECK(heavyResult.attackSpawnRequests[0].initial.position.x == Catch::Approx(118.0f));
    CHECK(heavyResult.attackSpawnRequests[0].initial.position.y == Catch::Approx(20.0f));

    input = basicInput();
    input.geometry.meleeAttackEffectOffset = 72.0;
    input.geometry.projectileSpawnOffset = 108.0;
    input.normalSkill = skill(116, 0, 400.0, true);
    input.normalSkill.selectDistance = 4;
    input.normalSkill.extraProjectileCount = 1;
    input.targetDistance = 300.0;

    auto rangedResult = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);

    REQUIRE(rangedResult.attackSpawnRequests.size() == 1);
    CHECK(rangedResult.attackSpawnRequests.front().initial.position.x == Catch::Approx(118.0f));
    CHECK(rangedResult.attackSpawnRequests.front().initial.position.y == Catch::Approx(20.0f));
    CHECK(rangedResult.attackSpawnRequests.front().initial.additionalHitStrengthPcts == std::vector<int>{100});
}

TEST_CASE("BattleCastSystem_DashCastUsesDashRecoveryAndHitEffectRequest", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.dashAttackEnabled = true;
    input.unit.dashAttackReach = 350.0;
    input.unit.dashVelocity = { 4.0f, 0.0f, 0.0f };
    input.unit.dashHitCount = 3;
    input.geometry.dashHitPositionSpacing = 1.5;
    input.geometry.dashHitFrameStep = 4;
    input.normalSkill = skill(111, 0, 137.5);
    input.targetDistance = 220.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::Dash);

    REQUIRE(result.decision.operationType == BattleOperationType::Dash);
    CHECK(result.animation.recoveryFrames == 5);
    REQUIRE(result.attackSpawnRequests.size() == 3);

    CHECK(result.attackSpawnRequests[0].initial.position.x == Catch::Approx(80.5f));
    CHECK(result.attackSpawnRequests[0].initialFrame == 4);
    CHECK(result.attackSpawnRequests[0].initial.velocity.x == Catch::Approx(4.0f));
    CHECK(result.attackSpawnRequests[0].initial.castSubrequestKind == BattleAttackCastSubrequestKind::DashHit);

    CHECK(result.attackSpawnRequests[1].initial.position.x == Catch::Approx(82.0f));
    CHECK(result.attackSpawnRequests[1].initialFrame == 8);

    CHECK(result.attackSpawnRequests[2].initial.position.x == Catch::Approx(83.5f));
    CHECK(result.attackSpawnRequests[2].initialFrame == 12);
    CHECK(result.attackSpawnRequests[2].initial.totalFrame == 30);
    CHECK_FALSE(result.attackSpawnRequests[2].initial.track);
    CHECK_FALSE(result.attackSpawnRequests[2].initial.through);
    CHECK(result.postDashRetreatVelocity.x == Catch::Approx(-4.0f));
    CHECK(result.postDashRetreatVelocity.y == Catch::Approx(0.0f));
    CHECK(result.postDashRetreatFrames == 5);

    input.unit.dashVelocity = { 8.0f, 0.0f, 0.0f };
    auto fasterResult = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::Dash);

    REQUIRE(fasterResult.attackSpawnRequests.size() == 3);
    CHECK(fasterResult.attackSpawnRequests[0].initial.position.x == Catch::Approx(result.attackSpawnRequests[0].initial.position.x));
    CHECK(fasterResult.attackSpawnRequests[1].initial.position.x == Catch::Approx(result.attackSpawnRequests[1].initial.position.x));
    CHECK(fasterResult.attackSpawnRequests[2].initial.position.x == Catch::Approx(result.attackSpawnRequests[2].initial.position.x));
    CHECK(fasterResult.attackSpawnRequests[0].initial.velocity.x == Catch::Approx(8.0f));
    CHECK(fasterResult.postDashRetreatVelocity.x == Catch::Approx(-8.0f));
}

TEST_CASE("BattleCastSystem_DashCastCanEmitExplicitFollowUpSkillRequest", "[battle][cast]")
{
    auto input = basicInput();
    input.unit.dashAttackEnabled = true;
    input.unit.dashAttackReach = 350.0;
    input.unit.dashVelocity = { 4.0f, 0.0f, 0.0f };
    input.unit.dashHitCount = 1;
    input.unit.emitDashFollowUpSkillAttack = true;
    input.unit.dashFollowUpOperationType = BattleOperationType::RangedProjectile;
    input.normalSkill = skill(114, 1, 137.5);
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 220.0;

    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::Dash);

    REQUIRE(result.decision.operationType == BattleOperationType::Dash);
    REQUIRE(result.attackSpawnRequests.size() == 2);
    CHECK(result.attackSpawnRequests[0].initial.castSubrequestKind == BattleAttackCastSubrequestKind::DashHit);
    CHECK(result.attackSpawnRequests[1].initial.castSubrequestKind == BattleAttackCastSubrequestKind::DashFollowUpSkill);
    CHECK(result.attackSpawnRequests[1].initial.operationType == BattleOperationType::RangedProjectile);
    CHECK(result.attackSpawnRequests[1].initial.totalFrame == 24);
    CHECK(result.attackSpawnRequests[1].initial.velocity.x == Catch::Approx(12.0f));
}

TEST_CASE("BattleCastSystem_OutputIsDeterministicForSameSeedAndInput", "[battle][cast]")
{
    auto input = basicInput();
    input.normalSkill = skill(108, 1, 400.0);
    input.normalSkill.name = "定序招式";
    input.normalSkill.visualEffectId = 99;
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 250.0;

    auto first = BattleCastPlanner().plan(input);
    auto second = BattleCastPlanner().plan(input);

    REQUIRE(first.decision.canCast);
    REQUIRE(second.decision.canCast);
    checkResultEquals(first, second);
}

TEST_CASE("BattleCastSystem_AdvanceOperationCountAfterCommittedMeleeCast", "[battle][cast][unit]")
{
    CHECK(advanceOperationCountAfterCommittedCast(
              0,
              false,
              BattleOperationType::Melee,
              TestStrengthenedMeleeOperationCountThreshold) == 1);
    CHECK(advanceOperationCountAfterCommittedCast(
              2,
              false,
              BattleOperationType::Melee,
              TestStrengthenedMeleeOperationCountThreshold) == 0);
    CHECK(advanceOperationCountAfterCommittedCast(
              1,
              true,
              BattleOperationType::Melee,
              TestStrengthenedMeleeOperationCountThreshold) == 0);
    CHECK(advanceOperationCountAfterCommittedCast(
              2,
              false,
              BattleOperationType::RangedProjectile,
              TestStrengthenedMeleeOperationCountThreshold) == 2);
}

TEST_CASE("BattleCastLifecycle_UsesDistinctStrongIdsAndMonotonicAttackOrdinals", "[battle][cast][lifecycle]")
{
    STATIC_REQUIRE_FALSE(std::is_same_v<BattleCastId, BattleAttackId>);
    STATIC_REQUIRE_FALSE(std::is_same_v<BattleCastId, BattleCastWorkId>);

    BattleCastLifecycle lifecycle;
    const auto cast = lifecycle.beginRootCast({
        4,
        108,
        true,
        CastOriginKind::Ultimate,
        CastPropagationPolicy::SourceRules,
    });
    const auto root = lifecycle.reserveAttack(cast.provenance.castId, {
        .rootAttack = true,
        .mainProjectile = true,
    });
    const auto side = lifecycle.reserveAttack(cast.provenance.castId, {
        .mainProjectile = false,
        .sharedHitGroupId = 9,
        .propagation = CastPropagationPolicy::SourceHitRulesOnly,
    });

    CHECK(cast.provenance.rootCastId == cast.provenance.castId);
    CHECK_FALSE(cast.provenance.parentCastId);
    CHECK(root.provenance.attackOrdinal == 0);
    CHECK(root.provenance.rootAttack);
    CHECK(root.provenance.propagation == CastPropagationPolicy::SourceRules);
    CHECK(side.provenance.attackOrdinal == 1);
    CHECK_FALSE(side.provenance.rootAttack);
    CHECK_FALSE(side.provenance.mainProjectile);
    CHECK(side.provenance.sharedHitGroupId == 9);
    CHECK(side.provenance.propagation == CastPropagationPolicy::SourceHitRulesOnly);
    CHECK(lifecycle.runtime(cast.provenance.castId).provenance.propagation
        == CastPropagationPolicy::SourceRules);
}

TEST_CASE("BattleCastLifecycle_QueueToLiveTransferCannotPrematurelySettle", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto cast = lifecycle.beginRootCast({ 2, 105, false });
    const auto attack = lifecycle.reserveAttack(cast.provenance.castId, {
        .rootAttack = true,
    });

    lifecycle.completeWork(cast.commitBarrier);
    CHECK(lifecycle.outstandingWork(cast.provenance.castId) == 1);
    CHECK(lifecycle.drainReadyEvents(10).empty());

    const BattleAttackId attackId{ 81 };
    lifecycle.transferToLiveAttack(attack.work, attackId);
    CHECK(lifecycle.workKind(attack.work) == CastWorkKind::LiveAttack);
    CHECK(lifecycle.outstandingWork(cast.provenance.castId) == 1);
    CHECK(lifecycle.drainReadyEvents(11).empty());

    const auto provenance = completeAttackProvenance(attack.provenance, attackId);
    lifecycle.recordHit(provenance, 9);
    lifecycle.recordHit(provenance, 3);
    lifecycle.recordActualHpDamage(provenance, 9, 27);
    lifecycle.recordActualHpDamage(provenance, 3, 41);
    lifecycle.completeWork(
        attack.work,
        CastWorkResult::attackFinished(AttackFinishReason::Expired));

    const auto continuation = lifecycle.drainReadyEvents(12);
    REQUIRE(continuation.size() == 1);
    CHECK(continuation[0].type == BattleCastLifecycleEventType::CastContinuation);
    CHECK(continuation[0].dispatchFrame == 12);
    CHECK(continuation[0].aggregate.distinctHitUnitIds == std::set<int>{ 3, 9 });
    CHECK(continuation[0].aggregate.highestActualHpDamage == 41);
    CHECK(continuation[0].aggregate.totalActualHpDamage == 68);
    REQUIRE(continuation[0].aggregate.attacksByOrdinal.size() == 1);
    CHECK(continuation[0].aggregate.attacksByOrdinal.at(0).finishReason
        == AttackFinishReason::Expired);

    const auto settled = lifecycle.drainReadyEvents(13);
    REQUIRE(settled.size() == 1);
    CHECK(settled[0].type == BattleCastLifecycleEventType::CastSettled);
    CHECK(settled[0].dispatchFrame == 13);
    CHECK_FALSE(lifecycle.containsCast(cast.provenance.castId));
    CHECK(lifecycle.activeCastCount() == 0);
    CHECK(lifecycle.trackedWorkCount() == 0);
    const auto lifecycleSnapshot = lifecycle.snapshot();
    REQUIRE(lifecycleSnapshot.retiredCasts.size() == 1);
    CHECK(lifecycleSnapshot.retiredCasts[0].continuationFrame == 12);
    CHECK(lifecycleSnapshot.retiredCasts[0].settledFrame == 13);
    CHECK(lifecycleSnapshot.retiredCasts[0].terminalReason
        == BattleCastTerminalReason::Settled);
    CHECK(lifecycle.drainReadyEvents(14).empty());
}

TEST_CASE("BattleCastLifecycle_CancelledPlanNeverDispatchesCastLifecycleEvents", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto planned = lifecycle.beginRootCast({ 2, 105, false });

    REQUIRE(planned.provenance.valid());
    CHECK(lifecycle.outstandingWork(planned.provenance.castId) == 1);

    lifecycle.cancelPlannedCast(planned, 17);

    CHECK(lifecycle.runtime(planned.provenance.castId).cancelledBeforeCommit);
    CHECK(lifecycle.runtime(planned.provenance.castId).cancelledFrame == 17);
    CHECK(lifecycle.runtime(planned.provenance.castId).terminalReason
        == BattleCastTerminalReason::PlannedCastCancelled);
    CHECK(lifecycle.outstandingWork(planned.provenance.castId) == 0);
    CHECK(lifecycle.drainReadyEvents(18).empty());
    CHECK_FALSE(lifecycle.containsCast(planned.provenance.castId));
    CHECK(lifecycle.activeCastCount() == 0);
    CHECK(lifecycle.trackedWorkCount() == 0);
    const auto snapshot = lifecycle.snapshot();
    REQUIRE(snapshot.retiredCasts.size() == 1);
    CHECK(snapshot.retiredCasts[0].cancelledFrame == 17);
    CHECK(lifecycle.drainReadyEvents(19).empty());
}

TEST_CASE("BattleCastLifecycle_DelayedContinuationWorkDefersSettlementUntilNextFrame", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto cast = lifecycle.beginRootCast({ 1, 200, false });
    lifecycle.completeWork(cast.commitBarrier);

    const auto continuation = lifecycle.drainReadyEvents(40);
    REQUIRE(continuation.size() == 1);
    CHECK(continuation.front().type == BattleCastLifecycleEventType::CastContinuation);

    const auto delayed = lifecycle.reserveDelayedEffectCommand(cast.provenance.castId);
    CHECK(lifecycle.workKind(delayed) == CastWorkKind::DelayedEffectCommand);
    CHECK(lifecycle.outstandingWork(cast.provenance.castId) == 1);
    CHECK(lifecycle.drainReadyEvents(41).empty());

    lifecycle.completeWork(delayed);
    const auto settled = lifecycle.drainReadyEvents(41);
    REQUIRE(settled.size() == 1);
    CHECK(settled.front().type == BattleCastLifecycleEventType::CastSettled);
}

TEST_CASE("BattleCastLifecycle_ParentSettlesOnlyAfterChildSettledEvent", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto parent = lifecycle.beginRootCast({ 1, 200, true });
    lifecycle.completeWork(parent.commitBarrier);

    const auto parentContinuation = lifecycle.drainReadyEvents(20);
    REQUIRE(parentContinuation.size() == 1);
    REQUIRE(parentContinuation[0].provenance.castId == parent.provenance.castId);

    const auto child = lifecycle.beginChildCast(parent.provenance.castId, {
        1,
        201,
        false,
        CastOriginKind::FreeRepeat,
        CastPropagationPolicy::SuppressUltimateRules,
    });
    CHECK(child.provenance.rootCastId == parent.provenance.rootCastId);
    REQUIRE(child.provenance.parentCastId);
    CHECK(*child.provenance.parentCastId == parent.provenance.castId);
    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 1);
    lifecycle.completeWork(child.commitBarrier);

    const auto childContinuation = lifecycle.drainReadyEvents(21);
    REQUIRE(childContinuation.size() == 1);
    CHECK(childContinuation[0].type == BattleCastLifecycleEventType::CastContinuation);
    CHECK(childContinuation[0].provenance.castId == child.provenance.castId);
    CHECK(lifecycle.containsCast(parent.provenance.castId));

    const auto childSettled = lifecycle.drainReadyEvents(22);
    REQUIRE(childSettled.size() == 1);
    CHECK(childSettled[0].type == BattleCastLifecycleEventType::CastSettled);
    CHECK(childSettled[0].provenance.castId == child.provenance.castId);
    CHECK_FALSE(lifecycle.containsCast(child.provenance.castId));
    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 0);
    CHECK(lifecycle.containsCast(parent.provenance.castId));

    const auto parentSettled = lifecycle.drainReadyEvents(23);
    REQUIRE(parentSettled.size() == 1);
    CHECK(parentSettled[0].type == BattleCastLifecycleEventType::CastSettled);
    CHECK(parentSettled[0].provenance.castId == parent.provenance.castId);
    CHECK_FALSE(lifecycle.containsCast(parent.provenance.castId));
    CHECK(lifecycle.activeCastCount() == 0);
    CHECK(lifecycle.trackedWorkCount() == 0);
}

TEST_CASE("BattleCastLifecycle_ReflectionChildOwnsCrossUnitAttackWithoutMergingAggregate",
          "[battle][cast][lifecycle][projectile_reflection]")
{
    BattleCastLifecycle lifecycle;
    const auto parent = lifecycle.beginRootCast({
        .sourceUnitId = 1,
        .magicId = 101,
    });
    const auto incoming = lifecycle.reserveAttack(parent.provenance.castId, {
        .rootAttack = true,
        .mainProjectile = true,
    });
    const BattleAttackId incomingAttackId{ 81 };
    lifecycle.transferToLiveAttack(incoming.work, incomingAttackId);
    const auto incomingProvenance = completeAttackProvenance(
        incoming.provenance,
        incomingAttackId);
    lifecycle.completeWork(parent.commitBarrier);

    const auto child = lifecycle.beginChildCast(parent.provenance.castId, {
        .sourceUnitId = 2,
        .magicId = -1,
        .ultimate = false,
        .origin = CastOriginKind::Reflection,
        .propagation = CastPropagationPolicy::SourceHitRulesOnly,
    });
    const auto reflected = lifecycle.reserveAttack(child.provenance.castId, {
        .parentAttackId = incomingAttackId,
        .origin = BattleAttackOriginKind::Reflection,
        .rootAttack = false,
        .mainProjectile = false,
        .propagation = CastPropagationPolicy::SourceHitRulesOnly,
    });
    const BattleAttackId reflectedAttackId{ 82 };
    lifecycle.transferToLiveAttack(reflected.work, reflectedAttackId);
    const auto reflectedProvenance = completeAttackProvenance(
        reflected.provenance,
        reflectedAttackId);
    lifecycle.completeWork(child.commitBarrier);

    CHECK(child.provenance.rootCastId == parent.provenance.rootCastId);
    REQUIRE(child.provenance.parentCastId);
    CHECK(*child.provenance.parentCastId == parent.provenance.castId);
    CHECK(child.provenance.sourceUnitId == 2);
    CHECK(child.provenance.magicId == -1);
    CHECK(child.provenance.origin == CastOriginKind::Reflection);
    CHECK(child.provenance.propagation == CastPropagationPolicy::SourceHitRulesOnly);
    REQUIRE(reflectedProvenance.parentAttackId);
    CHECK(*reflectedProvenance.parentAttackId == incomingAttackId);
    CHECK(reflectedProvenance.origin == BattleAttackOriginKind::Reflection);
    CHECK_FALSE(reflectedProvenance.mainProjectile);

    lifecycle.recordHit(incomingProvenance, 2);
    lifecycle.recordActualHpDamage(incomingProvenance, 2, 11);
    lifecycle.recordHit(reflectedProvenance, 1);
    lifecycle.recordActualHpDamage(reflectedProvenance, 1, 37);
    lifecycle.completeWork(
        incoming.work,
        CastWorkResult::attackFinished(AttackFinishReason::ReflectedAtHit));
    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 1);
    CHECK(lifecycle.drainReadyEvents(20).empty());

    lifecycle.completeWork(
        reflected.work,
        CastWorkResult::attackFinished(AttackFinishReason::SpentOnHit));
    const auto childContinuation = lifecycle.drainReadyEvents(21);
    REQUIRE(childContinuation.size() == 1);
    CHECK(childContinuation.front().provenance.castId == child.provenance.castId);
    CHECK(childContinuation.front().aggregate.totalActualHpDamage == 37);
    CHECK(lifecycle.containsCast(parent.provenance.castId));

    const auto childSettled = lifecycle.drainReadyEvents(22);
    REQUIRE(childSettled.size() == 1);
    CHECK(childSettled.front().provenance.castId == child.provenance.castId);
    CHECK(childSettled.front().aggregate.totalActualHpDamage == 37);
    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 0);

    const auto parentContinuation = lifecycle.drainReadyEvents(23);
    REQUIRE(parentContinuation.size() == 1);
    CHECK(parentContinuation.front().provenance.castId == parent.provenance.castId);
    CHECK(parentContinuation.front().aggregate.totalActualHpDamage == 11);
    CHECK(parentContinuation.front().aggregate.distinctHitUnitIds == std::set<int>{ 2 });
}

TEST_CASE("BattleCastLifecycle_CancelledChildPlanReleasesParentWork", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto parent = lifecycle.beginRootCast({ 1, 200, true });
    lifecycle.completeWork(parent.commitBarrier);
    REQUIRE(lifecycle.drainReadyEvents(30).size() == 1);

    const auto child = lifecycle.beginChildCast(parent.provenance.castId, {
        1,
        201,
        false,
        CastOriginKind::FreeRepeat,
        CastPropagationPolicy::SuppressUltimateRules,
    });
    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 1);

    lifecycle.cancelPlannedCast(child, 31);

    CHECK(lifecycle.outstandingWork(parent.provenance.castId) == 0);
    const auto parentSettled = lifecycle.drainReadyEvents(32);
    REQUIRE(parentSettled.size() == 1);
    CHECK(parentSettled[0].type == BattleCastLifecycleEventType::CastSettled);
    CHECK(parentSettled[0].provenance.castId == parent.provenance.castId);
    CHECK(lifecycle.activeCastCount() == 0);
    CHECK(lifecycle.trackedWorkCount() == 0);

    const auto snapshot = lifecycle.snapshot();
    REQUIRE(snapshot.retiredCasts.size() == 2);
    const auto cancelled = std::ranges::find_if(
        snapshot.retiredCasts,
        [&](const BattleCastRuntime& runtime)
        {
            return runtime.provenance.castId == child.provenance.castId;
        });
    REQUIRE(cancelled != snapshot.retiredCasts.end());
    CHECK(cancelled->cancelledFrame == 31);
    CHECK(cancelled->terminalReason == BattleCastTerminalReason::PlannedCastCancelled);
}

TEST_CASE("BattleCastLifecycle_BattleEndArchivesAndSuppressesOutstandingWork", "[battle][cast][lifecycle]")
{
    BattleCastLifecycle lifecycle;
    const auto cast = lifecycle.beginRootCast({ 2, 105, true });
    const auto queued = lifecycle.reserveAttack(cast.provenance.castId, {
        .rootAttack = true,
    });
    const auto live = lifecycle.reserveAttack(cast.provenance.castId);
    lifecycle.transferToLiveAttack(live.work, BattleAttackId{ 81 });
    lifecycle.reserveDelayedEffectCommand(cast.provenance.castId);
    lifecycle.completeWork(cast.commitBarrier);
    lifecycle.completeWork(
        queued.work,
        CastWorkResult::attackFinished(AttackFinishReason::BattleEnded));

    const auto beforeEnd = lifecycle.snapshot();
    CHECK(std::ranges::count(
        beforeEnd.work,
        CastWorkKind::DelayedEffectCommand,
        &BattleCastWorkSnapshot::kind) == 1);

    lifecycle.cancelOutstandingForBattleEnd(40);

    CHECK(lifecycle.activeCastCount() == 0);
    CHECK(lifecycle.trackedWorkCount() == 0);
    CHECK(lifecycle.drainReadyEvents(40).empty());
    const auto snapshot = lifecycle.snapshot();
    CHECK(snapshot.terminalState == BattleCastLifecycleTerminalState::BattleEnded);
    CHECK(snapshot.battleEndedFrame == 40);
    CHECK(snapshot.activeCasts.empty());
    CHECK(snapshot.work.empty());
    REQUIRE(snapshot.retiredCasts.size() == 1);
    const auto& retired = snapshot.retiredCasts[0];
    CHECK(retired.cancelledFrame == 40);
    CHECK(retired.terminalReason == BattleCastTerminalReason::BattleEnded);
    CHECK(retired.aggregate.attacksByOrdinal.at(queued.provenance.attackOrdinal).finishReason
        == AttackFinishReason::BattleEnded);
    CHECK(retired.aggregate.attacksByOrdinal.at(live.provenance.attackOrdinal).finishReason
        == AttackFinishReason::BattleEnded);
}

TEST_CASE("BattleCastSystem_TrackedRootCastBindsEveryInitialRequestBeforeSpawn", "[battle][cast][lifecycle]")
{
    auto input = basicInput();
    input.normalSkill = skill(120, 1, 400.0);
    input.normalSkill.selectDistance = 4;
    input.targetDistance = 300.0;
    auto result = BattleCastPlanner().commitSelectedCast(
        input,
        false,
        BattleOperationType::RangedProjectile);
    REQUIRE(result.attackSpawnRequests.size() == 1);

    BattleCastLifecycle lifecycle;
    const auto cast = beginTrackedRootCastAttacks(
        lifecycle,
        result.decision,
        result.attackSpawnRequests);

    for (std::size_t i = 0; i < result.attackSpawnRequests.size(); ++i)
    {
        const auto& request = result.attackSpawnRequests[i];
        CHECK(request.provenance.cast.castId == cast.provenance.castId);
        CHECK(request.provenance.cast.rootCastId == cast.provenance.rootCastId);
        CHECK(request.provenance.attackOrdinal == static_cast<int>(i));
        CHECK(request.provenance.rootAttack == (i == 0));
        CHECK(request.provenance.mainProjectile == (i == 0));
        CHECK(request.castWork.valid());
    }
    CHECK(result.attackSpawnRequests[0].provenance.propagation
        == CastPropagationPolicy::SourceRules);
    CHECK(lifecycle.outstandingWork(cast.provenance.castId) == 2);
}

TEST_CASE("BattleActionCommitSystem_BlinkRecomputesChainVelocityForNewTargetDistance", "[battle][cast][blink][conduction]")
{
    auto castInput = basicInput();
    castInput.unit.position = { 0.0f, 0.0f, 0.0f };
    castInput.targetUnitId = 2;
    castInput.targetPosition = { 120.0f, 0.0f, 0.0f };
    castInput.targetDistance = 120.0;
    castInput.normalSkill = skill(116, 1, 400.0);
    castInput.normalSkill.form = BattleAttackForm::Chain;
    castInput.normalSkill.selectDistance = 6;

    auto cast = BattleCastPlanner().commitSelectedCast(castInput, false, BattleOperationType::RangedProjectile);
    REQUIRE(cast.attackSpawnRequests.size() == 1);
    CHECK(cast.attackSpawnRequests[0].initial.attackForm == BattleAttackForm::Chain);
    CHECK(cast.attackSpawnRequests[0].initial.totalFrame == 2);

    BattleRuntimeUnits units;
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 1, .team = 0, .alive = true, .motion = { .position = { 0.0f, 0.0f, 0.0f }, .facing = { 1.0f, 0.0f, 0.0f } } },
    });
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 2, .team = 1, .alive = true, .vitals = { .hp = 100, .maxHp = 100 }, .stats = { .defence = 100 }, .motion = { .position = { 120.0f, 0.0f, 0.0f } } },
    });
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 3, .team = 1, .alive = true, .vitals = { .hp = 20, .maxHp = 20 }, .stats = { .defence = 10 }, .motion = { .position = { 500.0f, 0.0f, 0.0f } } },
    });

    BattleActionCommitInput commitInput;
    commitInput.sourceUnitId = 1;
    commitInput.hasCast = true;
    commitInput.cast = std::move(cast);
    commitInput.committedFacing = { 1.0f, 0.0f, 0.0f };
    commitInput.mobility = KysChess::CastMobilityPolicy::BlinkAttack;
    commitInput.blinkUseWeakestTarget = true;
    commitInput.blinkReach = 300.0;
    commitInput.blinkGeometry.currentGridX = 0;
    commitInput.blinkGeometry.currentGridY = 0;
    commitInput.blinkGeometry.cells.push_back({
        .gridX = 5,
        .gridY = 0,
        .position = { 220.0f, 0.0f, 0.0f },
        .walkable = true,
        .occupied = false,
    });

    BattleRuntimeRandom random(7);
    const auto result = BattleActionCommitSystem().commit(commitInput, units, random);
    REQUIRE(result.blinkTeleports.size() == 1);
    REQUIRE(result.attackSpawnRequests.size() == 1);
    const auto& chain = result.attackSpawnRequests[0].initial;
    CHECK(chain.preferredTargetUnitId == 3);
    CHECK(chain.totalFrame == 2);
    const Pointf endPos = chain.position + chain.velocity * 2.0f;
    CHECK(endPos.x == Catch::Approx(500.0f));
    CHECK(endPos.y == Catch::Approx(0.0f));
}

TEST_CASE("BattleActionCommitSystem_BlinkAimsDualWieldChainFollowUpAtItsOwnTarget", "[battle][cast][blink][conduction][dual_wield]")
{
    auto castInput = basicInput();
    castInput.unit.position = { 0.0f, 0.0f, 0.0f };
    castInput.targetUnitId = 2;
    castInput.targetPosition = { 120.0f, 0.0f, 0.0f };
    castInput.targetDistance = 120.0;
    castInput.normalSkill = skill(116, 1, 400.0);
    castInput.normalSkill.form = BattleAttackForm::Chain;
    castInput.normalSkill.selectDistance = 6;

    auto cast = BattleCastPlanner().commitSelectedCast(castInput, false, BattleOperationType::RangedProjectile);
    REQUIRE(cast.attackSpawnRequests.size() == 1);
    cast.attackSpawnRequests[0].provenance.mainProjectile = true;

    BattleRuntimeUnits units;
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 1, .team = 0, .alive = true, .motion = { .position = { 0.0f, 0.0f, 0.0f }, .facing = { 1.0f, 0.0f, 0.0f } } },
    });
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 2, .team = 1, .alive = true, .vitals = { .hp = 100, .maxHp = 100 }, .stats = { .defence = 100 }, .motion = { .position = { 120.0f, 0.0f, 0.0f } } },
    });
    // Weakest enemy on the +X side (blink destination target).
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 3, .team = 1, .alive = true, .vitals = { .hp = 20, .maxHp = 20 }, .stats = { .defence = 10 }, .motion = { .position = { 500.0f, 0.0f, 0.0f } } },
    });
    // Alternate enemy on the -X side (selected by 左右互搏 before blink retargeting).
    units.append(BattleRuntimeUnitRecord{
        .core = { .id = 4, .team = 1, .alive = true, .vitals = { .hp = 100, .maxHp = 100 }, .stats = { .defence = 100 }, .motion = { .position = { -150.0f, 60.0f, 0.0f } } },
    });

    BattleActionCommitInput commitInput;
    commitInput.sourceUnitId = 1;
    commitInput.hasCast = true;
    commitInput.cast = std::move(cast);
    commitInput.committedFacing = { 1.0f, 0.0f, 0.0f };
    commitInput.normalAttackActType = 1;
    commitInput.delayedAlternateAttack = KysChess::DelayedAlternateAttackBehavior{
        .delayFrames = 5,
        .damagePct = 50,
        .attackerBlockGainChancePct = 50,
    };
    commitInput.mobility = KysChess::CastMobilityPolicy::BlinkAttack;
    commitInput.blinkUseWeakestTarget = true;
    commitInput.blinkReach = 300.0;
    commitInput.blinkGeometry.currentGridX = 0;
    commitInput.blinkGeometry.currentGridY = 0;
    commitInput.blinkGeometry.cells.push_back({
        .gridX = 5,
        .gridY = 0,
        .position = { 220.0f, 0.0f, 0.0f },
        .walkable = true,
        .occupied = false,
    });

    BattleRuntimeRandom random(7);
    const auto result = BattleActionCommitSystem().commit(commitInput, units, random);
    REQUIRE(result.blinkTeleports.size() == 1);
    REQUIRE(result.attackSpawnRequests.size() == 2);

    const auto& mainChain = result.attackSpawnRequests[0].initial;
    const auto& followUpChain = result.attackSpawnRequests[1].initial;
    CHECK(mainChain.preferredTargetUnitId == 3);
    CHECK(mainChain.totalFrame == 2);
    const Pointf mainEnd = mainChain.position + mainChain.velocity * 2.0f;
    CHECK(mainEnd.x == Catch::Approx(500.0f));
    CHECK(mainEnd.y == Catch::Approx(0.0f));

    CHECK(followUpChain.castSubrequestKind == BattleAttackCastSubrequestKind::DualWieldFollowUp);
    CHECK(followUpChain.preferredTargetUnitId == 4);
    CHECK(followUpChain.requirePreferredTarget);
    CHECK(followUpChain.totalFrame == 2);
    const Pointf followUpEnd = followUpChain.position + followUpChain.velocity * 2.0f;
    CHECK(followUpEnd.x == Catch::Approx(-150.0f));
    CHECK(followUpEnd.y == Catch::Approx(60.0f));
}

TEST_CASE("BattleCastSystem_B7FormulaExactIntegerArithmeticFloorsAndOverflowGuard", "[battle][cast][b7]")
{
    const auto cfg = testCastConfig();
    CHECK(battleActionCooldownFloor(cfg, BattleOperationType::Melee) == 28);
    CHECK(battleActionCooldownFloor(cfg, BattleOperationType::RangedProjectile) == 23);
    CHECK(battleActionCooldownFloor(cfg, BattleOperationType::Dash) == 28);

    // Base melee: speed=0, prof=0, attackSpeed=0 => rate=400, factor=100, denom=40000 => 150 ticks (0.40 APS).
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 0, 0, 0) == 150);
    // Base ranged: rate=300 => 200 ticks (0.30 APS).
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::RangedProjectile, 0, 0, 0) == 200);
    // Negative stats clamped to 0.
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, -50, -30, 0) == 150);
    // Speed + proficiency additive: melee speed=100, prof=100 => rate=400+800=1200 => 6'000'000/120'000=50 ticks (1.20 APS).
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 100, 100, 0) == 50);
    // PercentagePointAdd haste/slow: +25% => factor=125 => 6'000'000/150'000=40 ticks; -50% => factor=50 => 100 ticks.
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 100, 100, 25) == 40);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 100, 100, -50) == 100);
    // 50% minimum factor floor: -75% on zero-stat melee clamps to factor=50 => 300 ticks (not 600).
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 0, 0, -75) == 300);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 100, 100, -200) == 100);
    // 300% maximum factor cap: +300% on zero-stat ranged clamps to factor=300 => 67 ticks (not 50, above 23 floor).
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::RangedProjectile, 0, 0, 300) == 67);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::RangedProjectile, 0, 0, 200) == 67);
    // Dash cooldown scales with factor within [50%, 300%] and obeys 28-tick floor.
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Dash, 0, 0, 0) == 45);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Dash, 0, 0, 100) == 28);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Dash, 0, 0, -75) == 90);
    // Overflow guard on oversized inputs hits exact operation floor without UB.
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Melee, 1'000'000'000, 1'000'000'000, 1'000'000) == 28);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::RangedProjectile, 1'000'000'000, 1'000'000'000, 1'000'000) == 23);
    CHECK(battleActionCooldownFrames(cfg, BattleOperationType::Dash, 0, 0, 1'000'000'000) == 28);
    CHECK(battleEffectiveAttackSpeed(cfg, BattleOperationType::Melee, 100, 100, 0) == Catch::Approx(1.2));
}

TEST_CASE("BattleFrameRunner_MinimumFloorReleasesAcrossAllJitterValuesForMeleeRangedAndDash",
          "[battle][cast][b7][jitter][regression]")
{
    for (const auto op : { BattleOperationType::Melee, BattleOperationType::RangedProjectile, BattleOperationType::Dash })
    {
        const int expectedFloor = battleActionCooldownFloor(testCastConfig(), op);
        std::set<int> observedCastFrames;
        for (unsigned int seed = 1; seed <= 40 && observedCastFrames.size() < 3; ++seed)
        {
            auto input = basicInput();
            input.unit.id = 0;
            input.unit.mp = 0;
            input.unit.maxMp = 100;
            input.unit.speed = 500;
            input.unit.hasEquippedSkill = true;
            input.normalSkill = skill(120, op == BattleOperationType::RangedProjectile ? 1 : 0,
                op == BattleOperationType::RangedProjectile ? 400.0 : 137.5,
                op == BattleOperationType::RangedProjectile);
            input.normalSkill.actProperty = 500;
            input.targetUnitId = 1;
            input.targetDistance = op == BattleOperationType::Dash ? 200.0 : 100.0;
            input.targetPosition = op == BattleOperationType::Dash
                ? Pointf{ 210.0f, 20.0f, 0.0f }
                : Pointf{ 82.0f, 20.0f, 0.0f };

            BattleRuntimeState state;
            state.gridTransform.tileWidth = 50;
            state.random = BattleRuntimeRandom(seed);
            auto caster = runtimeUnit(0, 0, input.unit);
            caster.actPropertiesByMagicType[1] = 500;
            appendRuntimeUnit(state, makeRuntimeUnitSpawn(caster));
            auto target = runtimeUnit(1, 1, input.unit);
            target.vitals.hp = 10000;
            target.vitals.maxHp = 10000;
            target.motion.position = input.targetPosition;
            target.canAttack = false;
            appendRuntimeUnit(state, makeRuntimeUnitSpawn(target));
            configureRuntimeActionPlan(state, input);
            state.effectCommands.attributeModifiers.push_back({
                .sequence = 1,
                .binding = { .kind = KysChess::EffectSourceKind::Combo, .sourceId = 1, .ownerUnitId = 0, .sourceTeam = 0 },
                .ruleId = KysChess::EffectRuleId{ 1 },
                .targetUnitId = 0,
                .attribute = KysChess::BattleAttribute::AttackSpeed,
                .operation = KysChess::AttributeOperation::PercentagePointAdd,
                .amount = 300,
            });
            if (op == BattleOperationType::Dash)
            {
                state.movement.config.meleeLocalTargetRadius = 150.0;
                state.effectRules.append(
                    KysChess::EffectSourceBinding{
                        .kind = KysChess::EffectSourceKind::Combo,
                        .sourceId = 1,
                        .ownerUnitId = 0,
                        .sourceTeam = 0,
                    },
                    KysChess::EffectRule{
                        .id = KysChess::EffectRuleId{ 2 },
                        .event = KysChess::EffectEvent::CastPlanned,
                        .actions = { KysChess::EffectAction{
                            .value = KysChess::ModifyCastAction{
                                .mobility = KysChess::CastMobilityPolicy::DashAttack,
                            },
                        } },
                    });
            }

            BattleFrameRunner runner;
            runner.runFrame(state);
            const auto* pending = state.units.require(0).pendingCast();
            REQUIRE(pending != nullptr);
            CHECK(pending->operationType == op);
            CHECK(state.units.requireCore(0).animation.cooldownMax == expectedFloor);
            observedCastFrames.insert(pending->castFrame);

            int releasedCount = 0;
            for (int tick = 0; tick < expectedFloor + 2; ++tick)
            {
                const auto frame = runner.runFrame(state);
                for (const auto& ev : frame.gameplayEvents)
                {
                    if (ev.type == BattleGameplayEventType::AttackSpawned && ev.sourceUnitId == 0)
                        ++releasedCount;
                }
                if (releasedCount > 0) break;
            }
            CHECK(releasedCount >= 1);
        }
        CHECK(observedCastFrames.size() == 3);
    }
}

TEST_CASE("BattleFrameRunner_ActiveCooldownResetOneTickBeforeReleasePreservesPendingCast",
          "[battle][cast][b7][berserk][regression]")
{
    auto input = basicInput();
    input.unit.id = 0;
    input.unit.mp = 0;
    input.unit.maxMp = 100;
    input.unit.hasEquippedSkill = true;
    input.normalSkill = skill(120, 0, 137.5);
    input.targetUnitId = 1;
    input.targetDistance = 100.0;

    BattleRuntimeState state;
    state.gridTransform.tileWidth = 50;
    state.random = BattleRuntimeRandom(1);
    appendRuntimeUnit(state, makeRuntimeUnitSpawn(runtimeUnit(0, 0, input.unit)));
    auto target = runtimeUnit(1, 1, input.unit);
    target.vitals.hp = 10000;
    target.vitals.maxHp = 10000;
    target.motion.position = input.targetPosition;
    target.canAttack = false;
    appendRuntimeUnit(state, makeRuntimeUnitSpawn(target));
    configureRuntimeActionPlan(state, input);

    BattleFrameRunner runner;
    runner.runFrame(state);
    auto* pending = state.units.require(0).pendingCast();
    REQUIRE(pending != nullptr);
    const int castFrame = pending->castFrame;

    // Advance until 1 tick before castFrame.
    while (state.units.requireCore(0).animation.actFrame < castFrame - 1)
    {
        runner.runFrame(state);
    }
    REQUIRE(state.units.require(0).pendingCast() != nullptr);

    // Apply a full ActiveCooldown reduction (like Berserk's ready-next-action).
    EffectCommand resetCmd{
        .metadata = {
            .binding = { .kind = KysChess::EffectSourceKind::Combo, .sourceId = 1, .ownerUnitId = 0, .sourceTeam = 0 },
            .ruleId = KysChess::EffectRuleId{ 1 },
            .event = KysChess::EffectEvent::FrameAdvanced,
            .targetUnitId = 0,
            .eventSourceUnitId = 0,
        },
        .value = ChangeResourceEffectCommand{
            .resource = KysChess::BattleResource::ActiveCooldown,
            .amount = 1000,
            .kind = KysChess::ResourceChangeKind::Remove,
        },
    };
    BattleEffectCommandSystem().reduce(state, { resetCmd });
    // Pending release is protected: cooldown clamped to (castFrame - actFrame) + 2 = 3.
    CHECK(state.units.requireCore(0).animation.cooldown == (castFrame - state.units.requireCore(0).animation.actFrame) + 2);

    int spawned = 0;
    for (int i = 0; i < 2; ++i)
    {
        const auto frame = runner.runFrame(state);
        for (const auto& ev : frame.gameplayEvents)
            if (ev.type == BattleGameplayEventType::AttackSpawned && ev.sourceUnitId == 0) ++spawned;
    }
    CHECK(spawned == 1);
    CHECK(state.units.require(0).pendingCast() == nullptr);
}

TEST_CASE("BattleFrameRunner_CappedDashAndNearReleaseResetPreserveFiveStepForwardDisplacement",
          "[battle][cast][dash][b7][regression]")
{
    for (const bool resetNearRelease : { false, true })
    {
        auto input = basicInput();
        input.unit.id = 0;
        input.unit.mp = 0;
        input.unit.maxMp = 100;
        input.unit.speed = 500;
        input.unit.hasEquippedSkill = true;
        input.normalSkill = skill(120, 0, 137.5);
        input.targetUnitId = 1;
        input.targetDistance = 200.0;
        input.targetPosition = { 210.0f, 20.0f, 0.0f };

        BattleRuntimeState state;
        state.gridTransform.tileWidth = 50;
        state.gridTransform.coordCount = 64;
        state.movementPhysics.terrain.tileWidth = 50.0;
        state.movementPhysics.terrain.coordCount = 64;
        state.movementPhysics.terrain.defaultSeparationDistance = 20.0;
        state.movementPhysics.terrain.walkableByCell.assign(64 * 64, 1);
        state.random = BattleRuntimeRandom(1);
        auto casterUnit = runtimeUnit(0, 0, input.unit);
        casterUnit.stats.speed = 0;
        casterUnit.motion.position = { 3200.0f, 3200.0f, 0.0f };
        input.unit.position = casterUnit.motion.position;
        input.targetPosition = { 3400.0f, 3200.0f, 0.0f };
        auto casterSpawn = makeRuntimeUnitSpawn(casterUnit);
        casterSpawn.movement.physics.position = casterUnit.motion.position;
        casterSpawn.movement.physics.movementDashCooldown = 999;
        appendRuntimeUnit(state, std::move(casterSpawn));
        auto target = runtimeUnit(1, 1, input.unit);
        target.stats.speed = 0;
        target.vitals.hp = 10000;
        target.vitals.maxHp = 10000;
        target.motion.position = input.targetPosition;
        target.canAttack = false;
        auto targetSpawn = makeRuntimeUnitSpawn(target);
        targetSpawn.movement.physics.position = target.motion.position;
        appendRuntimeUnit(state, std::move(targetSpawn));
        configureRuntimeActionPlan(state, input);
        state.effectCommands.attributeModifiers.push_back({
            .sequence = 1,
            .binding = { .kind = KysChess::EffectSourceKind::Combo, .sourceId = 1, .ownerUnitId = 0, .sourceTeam = 0 },
            .ruleId = KysChess::EffectRuleId{ 1 },
            .targetUnitId = 0,
            .attribute = KysChess::BattleAttribute::AttackSpeed,
            .operation = KysChess::AttributeOperation::PercentagePointAdd,
            .amount = 300,
        });
        state.movement.config.meleeLocalTargetRadius = 150.0;
        state.effectRules.append(
            KysChess::EffectSourceBinding{
                .kind = KysChess::EffectSourceKind::Combo,
                .sourceId = 1,
                .ownerUnitId = 0,
                .sourceTeam = 0,
            },
            KysChess::EffectRule{
                .id = KysChess::EffectRuleId{ 2 },
                .event = KysChess::EffectEvent::CastPlanned,
                .actions = { KysChess::EffectAction{
                    .value = KysChess::ModifyCastAction{
                        .mobility = KysChess::CastMobilityPolicy::DashAttack,
                    },
                } },
            });

        BattleFrameRunner runner;
        runner.runFrame(state);
        REQUIRE(state.units.require(0).pendingCast() != nullptr);
        REQUIRE(state.units.require(0).pendingCast()->operationType == BattleOperationType::Dash);
        const int castFrame = state.units.require(0).pendingCast()->castFrame;

        while (state.units.requireCore(0).animation.actFrame < castFrame - 1)
            runner.runFrame(state);

        if (resetNearRelease)
        {
            EffectCommand resetCmd{
                .metadata = {
                    .binding = { .kind = KysChess::EffectSourceKind::Combo, .sourceId = 1, .ownerUnitId = 0, .sourceTeam = 0 },
                    .ruleId = KysChess::EffectRuleId{ 3 },
                    .event = KysChess::EffectEvent::FrameAdvanced,
                    .targetUnitId = 0,
                    .eventSourceUnitId = 0,
                },
                .value = ChangeResourceEffectCommand{
                    .resource = KysChess::BattleResource::ActiveCooldown,
                    .amount = 1000,
                    .kind = KysChess::ResourceChangeKind::Remove,
                },
            };
            BattleEffectCommandSystem().reduce(state, { resetCmd });
        }

        const float startX = state.units.requireCore(0).motion.position.x;
        const Point startGrid = state.units.requireCore(0).grid;
        int dashCommitFrames = 0;
        int forwardStepsObserved = 0;
        bool crossedGridTile = false;
        float prevX = startX;
        float maxX = startX;
        for (int step = 0; step < 10; ++step)
        {
            const auto frame = runner.runFrame(state);
            bool spawnedThisFrame = false;
            for (const auto& ev : frame.gameplayEvents)
            {
                if (ev.type == BattleGameplayEventType::AttackSpawned
                    && ev.sourceUnitId == 0)
                    spawnedThisFrame = true;
            }
            if (spawnedThisFrame) ++dashCommitFrames;
            const auto& nowUnit = state.units.requireCore(0);
            const float nowX = nowUnit.motion.position.x;
            const Point expectedGrid = state.gridTransform.toGrid(nowUnit.motion.position);
            CHECK(nowUnit.grid.x == expectedGrid.x);
            CHECK(nowUnit.grid.y == expectedGrid.y);
            if (nowUnit.grid.x != startGrid.x || nowUnit.grid.y != startGrid.y) crossedGridTile = true;
            if (nowX > prevX + 0.5f) ++forwardStepsObserved;
            maxX = std::max(maxX, nowX);
            prevX = nowX;
        }
        CHECK(dashCommitFrames == 1);
        CHECK(forwardStepsObserved >= 5);
        CHECK(crossedGridTile);
        CHECK(maxX > startX + 10.0f);
    }
}

TEST_CASE("BattleFrameRunner_UnitKilledMidDashClearsDashMomentumAndFollowsDeathKick",
          "[battle][cast][dash][death][regression]")
{
    auto input = basicInput();
    input.unit.id = 0;
    input.unit.mp = 0;
    input.unit.maxMp = 100;
    input.unit.speed = 0;
    input.unit.hasEquippedSkill = true;
    input.normalSkill = skill(120, 0, 137.5, false);
    input.targetUnitId = 1;
    input.targetDistance = 200.0;

    BattleRuntimeState state;
    state.gridTransform.tileWidth = 50;
    state.gridTransform.coordCount = 64;
    state.movementPhysics.terrain.tileWidth = 50.0;
    state.movementPhysics.terrain.coordCount = 64;
    state.movementPhysics.terrain.defaultSeparationDistance = 20.0;
    state.movementPhysics.terrain.walkableByCell.assign(64 * 64, 1);
    state.random = BattleRuntimeRandom(1);

    auto casterUnit = runtimeUnit(0, 0, input.unit);
    casterUnit.stats.speed = 0;
    casterUnit.vitals.hp = 10;
    casterUnit.vitals.maxHp = 100;
    casterUnit.motion.position = { 3200.0f, 3200.0f, 0.0f };
    casterUnit.grid = state.gridTransform.toGrid(casterUnit.motion.position);
    input.unit.position = casterUnit.motion.position;
    input.targetPosition = { 3400.0f, 3200.0f, 0.0f };
    auto casterSpawn = makeRuntimeUnitSpawn(casterUnit);
    casterSpawn.movement.physics.position = casterUnit.motion.position;
    casterSpawn.movement.physics.movementDashCooldown = 999;
    appendRuntimeUnit(state, std::move(casterSpawn));

    auto target = runtimeUnit(1, 1, input.unit);
    target.stats.speed = 0;
    target.vitals.hp = 10000;
    target.vitals.maxHp = 10000;
    target.motion.position = input.targetPosition;
    target.grid = state.gridTransform.toGrid(target.motion.position);
    target.canAttack = false;
    auto targetSpawn = makeRuntimeUnitSpawn(target);
    targetSpawn.movement.physics.position = target.motion.position;
    appendRuntimeUnit(state, std::move(targetSpawn));

    configureRuntimeActionPlan(state, input);
    state.movement.config.meleeLocalTargetRadius = 150.0;
    state.effectRules.append(
        KysChess::EffectSourceBinding{
            .kind = KysChess::EffectSourceKind::Combo,
            .sourceId = 1,
            .ownerUnitId = 0,
            .sourceTeam = 0,
        },
        KysChess::EffectRule{
            .id = KysChess::EffectRuleId{ 2 },
            .event = KysChess::EffectEvent::CastPlanned,
            .actions = { KysChess::EffectAction{
                .value = KysChess::ModifyCastAction{
                    .mobility = KysChess::CastMobilityPolicy::DashAttack,
                },
            } },
        });

    BattleFrameRunner runner;
    runner.runFrame(state);
    REQUIRE(state.units.require(0).pendingCast() != nullptr);
    REQUIRE(state.units.require(0).pendingCast()->operationType == BattleOperationType::Dash);

    // Run until forward Dash momentum is active (actionDashFrames > 0, moving +X).
    for (int f = 0; f < 40 && state.units.require(0).movement.physics.actionDashFrames == 0; ++f)
        runner.runFrame(state);
    REQUIRE(state.units.require(0).movement.physics.actionDashFrames > 1);
    REQUIRE(state.units.require(0).movement.physics.actionDashVelocity.x > 1.0f);

    // Kill the dashing unit from attacker 1 at +X (so death kick launches toward -X, opposite to Dash).
    BattlePendingDamageIntent lethalIntent;
    lethalIntent.request.attackerUnitId = 1;
    lethalIntent.request.defenderUnitId = 0;
    lethalIntent.request.baseDamage = 500;
    lethalIntent.request.damageKind = KysChess::BattleDamageKind::Pure;
    lethalIntent.request.preResolvedDamage = true;
    state.nextFrame.queueDamage(std::move(lethalIntent));
    runner.runFrame(state);
    REQUIRE_FALSE(state.units.requireCore(0).alive);
    CHECK(state.units.require(0).movement.physics.actionDashFrames == 0);
    CHECK(state.units.require(0).movement.physics.postDashRetreatFrames == 0);
    const float deathX = state.units.requireCore(0).motion.position.x;

    // Next corpse physics tick must follow the -X death kick, not resume +X Dash velocity.
    runner.runFrame(state);
    CHECK(state.units.requireCore(0).motion.position.x < deathX);
}
