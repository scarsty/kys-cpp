#include "battle/BattleCombatIntent.h"

#include <catch2/catch_test_macros.hpp>

using namespace KysChess::Battle;

namespace
{

BattleSkillState skill(BattleAttackForm form, double reach = 400.0)
{
    BattleSkillState state;
    state.id = 1;
    state.name = "test";
    state.operation = battleSkillOperation(form);
    state.magicType = 1;
    state.reach = reach;
    state.form = form;

    return state;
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
    CombatIntentInput input;
    input.canStartAttack = true;
    input.hasEquippedSkill = false;
    input.ultimateReady = true;
    input.targetDistance = 100.0;
    input.meleeAttackReach = 137.5;
    input.dashAttackReach = 375.0;
    input.plannedSkill = skill(BattleAttackForm::Melee, 137.5);

    BattleCombatIntentPlanner planner;
    auto intent = planner.select(input);
    CHECK(intent.equipPlannedSkill);
    CHECK(intent.announceUltimate);
    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::Melee);

    input.ultimateReady = false;
    intent = planner.select(input);
    CHECK(intent.equipPlannedSkill);
    CHECK_FALSE(intent.announceUltimate);
}

TEST_CASE("BattleCombatIntent_PreservesMeleeBasicForcedRangedAndDashAttackRules", "[battle][intent]")
{
    CombatIntentInput forcedRanged;
    forcedRanged.canStartAttack = true;
    forcedRanged.hasEquippedSkill = true;
    forcedRanged.targetDistance = 300.0;
    forcedRanged.meleeAttackReach = 137.5;
    forcedRanged.dashAttackReach = 375.0;
    forcedRanged.plannedSkill = skill(BattleAttackForm::Ranged, 425.0);

    BattleCombatIntentPlanner planner;
    auto intent = planner.select(forcedRanged);
    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::RangedProjectile);

    CombatIntentInput forcedRangedArea = forcedRanged;
    forcedRangedArea.plannedSkill = skill(BattleAttackForm::Ring, 425.0);
    intent = planner.select(forcedRangedArea);
    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::RangedProjectile);

    CombatIntentInput meleeDash = forcedRanged;
    meleeDash.dashAttackEnabled = true;
    meleeDash.plannedSkill = skill(BattleAttackForm::Melee, 137.5);
    intent = planner.select(meleeDash);
    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::Dash);
}

TEST_CASE("BattleCombatIntent_BlocksAttackWhileMovementDashContinues", "[battle][intent]")
{
    CombatIntentInput input;
    input.canStartAttack = true;
    input.hasEquippedSkill = false;
    input.ultimateReady = true;
    input.movementDashActive = true;
    input.targetDistance = 100.0;
    input.meleeAttackReach = 137.5;
    input.dashAttackReach = 375.0;
    input.plannedSkill = skill(BattleAttackForm::Melee, 137.5);

    auto intent = BattleCombatIntentPlanner().select(input);
    CHECK(intent.equipPlannedSkill);
    CHECK(intent.announceUltimate);
    CHECK_FALSE(intent.startAttack);
}

TEST_CASE("BattleCombatIntent_DashAttackDoesNotExtendRangedSkillReach", "[battle][intent]")
{
    CombatIntentInput input;
    input.canStartAttack = true;
    input.hasEquippedSkill = true;
    input.dashAttackEnabled = true;
    input.targetDistance = 320.0;
    input.meleeAttackReach = 137.5;
    input.dashAttackReach = 375.0;
    input.plannedSkill = skill(BattleAttackForm::Ranged, 240.0);

    auto intent = BattleCombatIntentPlanner().select(input);

    CHECK_FALSE(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::None);
}

TEST_CASE("BattleCombatIntent_RangedSkillIgnoresDashAttackWhenInReach", "[battle][intent]")
{
    CombatIntentInput input;
    input.canStartAttack = true;
    input.hasEquippedSkill = true;
    input.dashAttackEnabled = true;
    input.targetDistance = 160.0;
    input.meleeAttackReach = 137.5;
    input.dashAttackReach = 375.0;
    input.plannedSkill = skill(BattleAttackForm::Ranged, 240.0);

    auto intent = BattleCombatIntentPlanner().select(input);

    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::RangedProjectile);
}

TEST_CASE("BattleCombatIntent_BlinkAttackStartsMeleeOutsideNormalReach", "[battle][intent]")
{
    CombatIntentInput input;
    input.canStartAttack = true;
    input.hasEquippedSkill = true;
    input.blinkAttackEnabled = true;
    input.targetDistance = 1200.0;
    input.meleeAttackReach = 137.5;
    input.dashAttackReach = 375.0;
    input.plannedSkill = skill(BattleAttackForm::Melee, 137.5);

    auto intent = BattleCombatIntentPlanner().select(input);

    CHECK(intent.startAttack);
    CHECK(intent.operationType == BattleOperationType::Melee);
}
