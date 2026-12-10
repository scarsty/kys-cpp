#ifndef KYS_SRC_BATTLE_BATTLE_CORE_ANTI_COMBO_H
#define KYS_SRC_BATTLE_BATTLE_CORE_ANTI_COMBO_H

#include "BattleFrameContext.h"

#include <vector>

namespace KysChess::Battle::CoreDetail
{

void applyRuntimeDeathComboConsequences(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    const std::vector<int>& deadUnitIds,
    std::vector<BattleLogEvent>& logEvents);

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_ANTI_COMBO_H
