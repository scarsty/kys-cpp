#include "BattleCombatIntent.h"

namespace KysChess::Battle
{

CombatIntent BattleCombatIntentPlanner::select(const CombatIntentInput& input) const
{
    CombatIntent intent;
    bool hasPlannedSkill = input.plannedSkill.id >= 0;
    intent.equipPlannedSkill = input.canStartAttack && !input.hasEquippedSkill && hasPlannedSkill;
    intent.announceUltimate = intent.equipPlannedSkill && input.ultimateReady;

    if (input.movementDashActive || !input.canStartAttack || !hasPlannedSkill)
    {
        return intent;
    }

    bool hasSkillForAttack = input.hasEquippedSkill || intent.equipPlannedSkill;
    if (!hasSkillForAttack)
    {
        return intent;
    }

    bool useDashAttack = input.dashAttackEnabled
        && input.plannedSkill.form == BattleAttackForm::Melee
        && input.targetDistance <= input.dashAttackReach
        && input.targetDistance > input.meleeAttackReach;
    if (useDashAttack)
    {
        intent.startAttack = true;
        intent.operationType = BattleOperationType::Dash;
        return intent;
    }

    const auto operationType = input.plannedSkill.operation;
    const double reach = input.plannedSkill.form == BattleAttackForm::Melee ? input.meleeAttackReach : input.plannedSkill.reach;
    if (operationType != BattleOperationType::None
        && (input.blinkAttackEnabled || input.targetDistance <= reach))
    {
        intent.startAttack = true;
        intent.operationType = operationType;
    }
    return intent;
}

}  // namespace KysChess::Battle
