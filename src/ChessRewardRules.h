#ifndef KYS_SRC_CHESS_REWARD_RULES_H
#define KYS_SRC_CHESS_REWARD_RULES_H

#include "ChessGameContent.h"
#include "ChessRunRandom.h"
#include "ChessSessionTypes.h"

namespace KysChess
{

const char* chessRewardTierLabel(int tier);

std::string chessChallengeRewardDescription(
    const ChessGameContent& content,
    const BalanceConfig::ChallengeReward& reward);

class ChessRewardRules
{
public:
    static ChessPendingReward backboneOpeningReward(const ChessGameContent& content);
    static void enqueueBackboneOpeningChoice(
        ChessSessionState& state,
        const ChessGameContent& content,
        std::vector<ChessSemanticEvent>& events);
    static void enqueueTalentComboChoice(
        ChessSessionState& state,
        const ChessGameContent& content,
        std::vector<ChessSemanticEvent>& events);
    static void enqueueCampaignRewards(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random,
        int completedFight,
        std::vector<ChessSemanticEvent>& events);
    static void enqueueChallengeReward(
        ChessSessionState& state,
        const ChessGameContent& content,
        const BalanceConfig::ChallengeDef& challenge,
        std::vector<ChessSemanticEvent>& events);
    static void enqueueForcedBan(
        ChessSessionState& state,
        const ChessGameContent& content,
        int slots,
        int maximumTier,
        std::vector<ChessSemanticEvent>& events,
        int minimumTier = 1);
    static void completePendingReward(
        ChessSessionState& state,
        std::vector<ChessSemanticEvent>& events);

    static ChessRuleErrorCode validate(
        const ChessSessionState& state,
        const ChessGameContent& content,
        const ChessAction& action);
    static void apply(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random,
        const ChessAction& action,
        std::vector<ChessSemanticEvent>& events);
};

}

#endif // KYS_SRC_CHESS_REWARD_RULES_H
