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

}  // namespace KysChess::Battle
