#include "battle/BattleCastSystem.h"
#include "battle/BattleCombatIntent.h"

#include <catch2/catch_test_macros.hpp>

using namespace KysChess::Battle;

namespace
{

BattleCastSkillState makeSkill(BattleAttackForm form, double reach = 400.0)
{
    BattleCastSkillState skill;
    skill.id = 1;
    skill.name = "test";
    skill.magicType = 1;
    skill.reach = reach;
    skill.form = form;
    return skill;
}

BattleCastConfig testCastConfig()
{
    BattleCastConfig config;
    config.castFrames = { 25, 20, 25 };
    config.recoveryFrames = { 4, 4, 5 };
    config.castFrameJitterRadius = 1;
    config.minimumCooldownAfterCastPadding = 2;
    config.meleeBaseAttackRateMilli = 400;
    config.nonMeleeBaseAttackRateMilli = 300;
    config.attackRateMilliPerStat = 4;
    config.dashBaseCooldownFrames = 45;
    config.minimumAttackSpeedFactorPct = 50;
    config.maximumAttackSpeedFactorPct = 300;
    config.normalCastMpDelta = 5;
    config.minimumFacingNorm = 0.0001;
    return config;
}

BattleCastInput makeBaseInput(BattleCastSkillState skill, double targetDistance, bool ultimate = false)
{
    BattleCastInput input;
    input.config = testCastConfig();
    input.unit.id = 1;
    input.unit.alive = true;
    input.unit.canStartAttack = true;
    input.unit.hasEquippedSkill = true;
    input.unit.meleeAttackReach = 137.5;
    input.unit.dashAttackReach = 375.0;
    input.targetUnitId = 2;
    input.targetPosition = { static_cast<float>(targetDistance), 0.0f, 0.0f };
    input.targetDistance = targetDistance;
    if (ultimate)
    {
        input.unit.mp = 100;
        input.unit.maxMp = 100;
        input.ultimateSkill = std::move(skill);
    }
    else
    {
        input.normalSkill = std::move(skill);
    }
    return input;
}

}  // namespace

TEST_CASE("BattleCombatIntent_OperationTypeMapping_MatchesSceneAnimationTypes", "[battle][intent]")
{
    CHECK(battleSkillOperation(BattleAttackForm::Melee) == BattleOperationType::Melee);
    CHECK(battleSkillOperation(BattleAttackForm::Ranged) == BattleOperationType::RangedProjectile);
    CHECK(battleSkillOperation(BattleAttackForm::Fan) == BattleOperationType::RangedProjectile);
    CHECK(battleSkillOperation(BattleAttackForm::Chain) == BattleOperationType::RangedProjectile);
    CHECK(battleSkillOperation(BattleAttackForm::Ring) == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCombatIntent_UltimateEquipsOnlyWhenReadyInputIsSet", "[battle][intent]")
{
    auto input = makeBaseInput(makeSkill(BattleAttackForm::Melee, 137.5), 100.0, true);
    input.unit.hasEquippedSkill = false;

    BattleCastPlanner planner;
    auto result = planner.plan(input);
    CHECK(result.decision.equipSkill);
    CHECK(result.decision.announceUltimate);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::Melee);

    input.unit.mp = 0;
    input.normalSkill = makeSkill(BattleAttackForm::Melee, 137.5);
    result = planner.plan(input);
    CHECK(result.decision.equipSkill);
    CHECK_FALSE(result.decision.announceUltimate);
}

TEST_CASE("BattleCombatIntent_PreservesMeleeBasicForcedRangedAndDashAttackRules", "[battle][intent]")
{
    BattleCastPlanner planner;

    auto forcedRanged = makeBaseInput(makeSkill(BattleAttackForm::Ranged, 425.0), 300.0);
    auto result = planner.plan(forcedRanged);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);

    auto forcedRangedArea = makeBaseInput(makeSkill(BattleAttackForm::Ring, 425.0), 300.0);
    result = planner.plan(forcedRangedArea);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);

    auto meleeDash = makeBaseInput(makeSkill(BattleAttackForm::Melee, 137.5), 300.0);
    meleeDash.unit.dashAttackEnabled = true;
    result = planner.plan(meleeDash);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::Dash);
}

TEST_CASE("BattleCombatIntent_BlocksAttackWhileMovementDashContinues", "[battle][intent]")
{
    auto input = makeBaseInput(makeSkill(BattleAttackForm::Melee, 137.5), 100.0, true);
    input.unit.hasEquippedSkill = false;
    input.unit.movementDashActive = true;

    const auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.equipSkill);
    CHECK(result.decision.announceUltimate);
    CHECK_FALSE(result.decision.canCast);
    CHECK(result.decision.reason == BattleCastBlockReason::MovementDashActive);
}

TEST_CASE("BattleCombatIntent_DashAttackDoesNotExtendRangedSkillReach", "[battle][intent]")
{
    auto input = makeBaseInput(makeSkill(BattleAttackForm::Ranged, 240.0), 320.0);
    input.unit.dashAttackEnabled = true;

    const auto result = BattleCastPlanner().plan(input);
    CHECK_FALSE(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::None);
}

TEST_CASE("BattleCombatIntent_RangedSkillIgnoresDashAttackWhenInReach", "[battle][intent]")
{
    auto input = makeBaseInput(makeSkill(BattleAttackForm::Ranged, 240.0), 160.0);
    input.unit.dashAttackEnabled = true;

    const auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCombatIntent_BlinkAttackStartsMeleeOutsideNormalReach", "[battle][intent]")
{
    auto input = makeBaseInput(makeSkill(BattleAttackForm::Melee, 137.5), 1200.0);
    input.unit.blinkAttackEnabled = true;

    const auto result = BattleCastPlanner().plan(input);
    CHECK(result.decision.canCast);
    CHECK(result.decision.operationType == BattleOperationType::Melee);
}
