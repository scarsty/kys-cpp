#ifndef KYS_SRC_BATTLE_BATTLE_COMBAT_INTENT_H
#define KYS_SRC_BATTLE_BATTLE_COMBAT_INTENT_H

#include "BattleAttackForm.h"

#include <string>

namespace KysChess
{
struct ModifyCastAction;
}

namespace KysChess::Battle
{
inline constexpr int DefaultForcedRangedSelectDistance = 6;

struct BattleSkillDeliverySettings
{
    BattleAttackForm form{};
    int selectDistance{};
    int projectileSpeedPct{};
};

BattleSkillDeliverySettings battleSkillDeliverySettings(
    BattleAttackForm form, int selectDistance, int projectileSpeedPct, const ModifyCastAction* rangeOverride);

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_COMBAT_INTENT_H
