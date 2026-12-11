#ifndef KYS_SRC_CHESS_PROGRESSION_SCREEN_H
#define KYS_SRC_CHESS_PROGRESSION_SCREEN_H

#include "ChessGameSession.h"
#include "ChessProgressionPlan.h"
#include "UiFlow.h"
#include "UiScreen.h"

namespace KysChess
{

UiTask<void> showChessProgressionScreen(
    UiFlow& ui,
    const ChessGameSession& session,
    int initialNodeId = -1);

}    // namespace KysChess

#endif    // KYS_SRC_CHESS_PROGRESSION_SCREEN_H
