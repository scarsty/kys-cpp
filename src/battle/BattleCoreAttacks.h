#ifndef KYS_SRC_BATTLE_BATTLE_CORE_ATTACKS_H
#define KYS_SRC_BATTLE_BATTLE_CORE_ATTACKS_H

#include "BattleFrameContext.h"

namespace KysChess::Battle::CoreDetail
{

void advanceAttacksAndResolveHits(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_ATTACKS_H
