#ifndef KYS_SRC_CHESS_PROGRESSION_RULES_H
#define KYS_SRC_CHESS_PROGRESSION_RULES_H

#include "HeadlessBattleRunner.h"
#include "ChessGameContent.h"
#include "PreparedChessBattle.h"
#include "ChessSessionTypes.h"

namespace KysChess
{

class ChessProgressionRules
{
public:
    static int baseVictoryGold(const ChessSessionState& state, const ChessGameContent& content);
    static int interestGold(const ChessSessionState& state, const ChessGameContent& content);
    static std::optional<int> nextInterestThreshold(const ChessSessionState& state, const ChessGameContent& content);
    static int projectedVictoryIncome(const ChessSessionState& state, const ChessGameContent& content);
    static int remainingVictoryBattles(const ChessSessionState& state, const ChessGameContent& content);
    static std::string lateBloomerReminder(const ChessSessionState& state, const ChessGameContent& content);
    static void applyBattleResult(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random,
        const HeadlessBattleResult& battle,
        std::vector<ChessSemanticEvent>& events);
};

}

#endif // KYS_SRC_CHESS_PROGRESSION_RULES_H
