#pragma once
#include "UiFlow.h"

namespace KysChess
{
class ChessGameSession;
[[nodiscard]] UiTask<void> showChessBattleOverview(
    UiFlow& ui, const ChessGameSession& session, bool startWhenReady = false);
}
