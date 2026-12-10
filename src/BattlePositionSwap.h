#pragma once

#include "BattleSceneInspector.h"
#include "BattleSceneUnitStore.h"
#include "UiFlow.h"

#include <functional>
#include <span>
#include <vector>

namespace KysChess
{
class ChessGameSession;
}

namespace BattlePositionSwap
{
using HitTargetsProvider = std::function<std::span<const BattleScenePieceHitTarget>()>;
using SwapHandler = std::function<void(int firstUnitId, int secondUnitId)>;

UiTask<void> runIfEnabled(
    UiFlow& ui,
    const KysChess::ChessGameSession& session,
    const BattleSceneUnitStore& units,
    const HitTargetsProvider& hitTargets,
    const SwapHandler& onSwap);
}
