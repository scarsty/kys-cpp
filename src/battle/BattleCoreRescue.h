#ifndef KYS_SRC_BATTLE_BATTLE_CORE_RESCUE_H
#define KYS_SRC_BATTLE_BATTLE_CORE_RESCUE_H

#include "BattleFrameContext.h"
#include "BattleDamageSystem.h"

#include <optional>
#include <vector>

namespace KysChess::Battle::CoreDetail
{

void applyRescueRepositionForDamage(
    BattleRuntimeState& state,
    const BattleDamageTransactionResult& transaction,
    std::vector<BattleLogEvent>& logEvents,
    std::vector<BattleVisualEvent>& visualEvents);

std::optional<BattleRescueTeleportDelta> applyOpeningRangedReposition(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    const EffectSourceBinding& binding);

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_RESCUE_H
