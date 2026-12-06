#include "BattleCombatIntent.h"

#include "../ChessBattleEffectTypes.h"

#include <algorithm>

namespace KysChess::Battle
{

BattleSkillDeliverySettings battleSkillDeliverySettings(
    BattleAttackForm form, int selectDistance, int projectileSpeedPct, const ModifyCastAction* rangeOverride)
{
    BattleSkillDeliverySettings settings{form, selectDistance, projectileSpeedPct};
    if (!rangeOverride)
        return settings;
    if (rangeOverride->rangeMode == CastRangeMode::Melee)
    {
        settings.form = BattleAttackForm::Melee;
        settings.selectDistance = 1;
    }
    else if (rangeOverride->rangeMode == CastRangeMode::Fan)
    {
        settings.form = BattleAttackForm::Fan;
    }
    else if (rangeOverride->rangeMode == CastRangeMode::Ranged)
    {
        settings.form = BattleAttackForm::Ranged;
        if (rangeOverride->selectDistanceOverride > 0)
            settings.selectDistance = rangeOverride->selectDistanceOverride;
        else if (form == BattleAttackForm::Melee || form == BattleAttackForm::Ring)
            settings.selectDistance = std::max(selectDistance, DefaultForcedRangedSelectDistance);
    }
    if (rangeOverride->projectileSpeedPct > 0)
        settings.projectileSpeedPct = rangeOverride->projectileSpeedPct;
    return settings;
}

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
