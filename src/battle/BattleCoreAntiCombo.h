#pragma once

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
