#pragma once

#include "BattleFrameContext.h"

namespace KysChess::Battle::CoreDetail
{

void advanceAttacksAndResolveHits(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

}    // namespace KysChess::Battle::CoreDetail
