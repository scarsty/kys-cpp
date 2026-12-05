#pragma once
#include "BattleLightingMasks.h"
#include "UiFlow.h"

namespace KysChess
{
class ChessGameSession;
[[nodiscard]] UiTask<BattleLightingMasks> showChessBattleOverview(
    UiFlow& ui, const ChessGameSession& session, bool startWhenReady = false);
}
