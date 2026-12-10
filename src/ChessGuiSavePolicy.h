#ifndef KYS_SRC_CHESS_GUI_SAVE_POLICY_H
#define KYS_SRC_CHESS_GUI_SAVE_POLICY_H

#include "ChessGameSession.h"

#include <utility>

namespace KysChess
{

inline bool isChessGuiStateContinuable(const ChessSessionState& state)
{
    switch (state.phase)
    {
    case ChessSessionPhase::Management:
        return true;
    case ChessSessionPhase::RewardChoice:
        return state.talent == ChessTalentId::Backbone && state.pendingRewards.size() == 1
            && state.pendingRewards.front().kind == ChessRewardKind::BackboneConversion;
    case ChessSessionPhase::BattlePreparation:
    case ChessSessionPhase::BattleResolution:
    case ChessSessionPhase::Complete:
        return false;
    }
    std::unreachable();
}

inline bool canPersistChessGuiState(const ChessGameSession& session)
{
    return session.isStableDecisionBoundary()
        && isChessGuiStateContinuable(session.state());
}

}

#endif // KYS_SRC_CHESS_GUI_SAVE_POLICY_H
