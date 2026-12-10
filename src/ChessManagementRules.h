#ifndef KYS_SRC_CHESS_MANAGEMENT_RULES_H
#define KYS_SRC_CHESS_MANAGEMENT_RULES_H

#include "ChessGameContent.h"
#include "ChessRunRandom.h"
#include "ChessSessionTypes.h"

namespace KysChess
{

class ChessManagementRules
{
public:
    static void initializeShop(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random);
    static void refreshShop(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random,
        std::vector<ChessSemanticEvent>* events = nullptr);

    static ChessRuleErrorCode validate(
        const ChessSessionState& state,
        const ChessGameContent& content,
        const ChessAction& action);

    static bool formationIsValid(
        const ChessSessionState& state,
        const std::vector<int>& formationSlots);
    static void maintainFormation(ChessSessionState& state);

    static void apply(
        ChessSessionState& state,
        const ChessGameContent& content,
        ChessRunRandom& random,
        const ChessAction& action,
        std::vector<ChessSemanticEvent>& events);

    static int maximumDeployment(const ChessSessionState& state, const ChessGameContent& content);
    static ChessRuleErrorCode deploymentReadiness(const ChessSessionState& state, const ChessGameContent& content);
    static std::vector<std::string> deploymentBonusSources(const ChessSessionState& state, const ChessGameContent& content);
    // Shared by purchase preview and commit; consumes no RNG and leaves state untouched on failure.
    static ChessRuleErrorCode resolvePurchase(ChessSessionState& state, const ChessGameContent& content,
        int shopSlot, std::vector<ChessSemanticEvent>& events, int* resultingInstanceId = nullptr,
        ChessPurchaseDestination destination = ChessPurchaseDestination::Automatic);
    static int experienceForNextLevel(const ChessSessionState& state, const ChessGameContent& content);
    static bool gainExperience(
        ChessSessionState& state,
        const ChessGameContent& content,
        int amount);
    static int maximumDeploymentAtLevel(const ChessGameContent& content, int level);
    static int maximumBanCount(const ChessSessionState& state, const ChessGameContent& content);
    static bool legendaryShopUnlocked(const ChessSessionState& state, const ChessGameContent& content);
    static std::vector<int> shopCandidatesForTier(
        const ChessSessionState& state,
        const ChessGameContent& content,
        int tier);
    static int pieceValue(const ChessSessionState& state, const ChessGameContent& content, int roleId, int star);
    static void resolveLateBloomerEvolution(
        ChessSessionState& state,
        const ChessGameContent& content,
        std::vector<ChessSemanticEvent>& events);
    static bool wouldGrantPieceMerge(const ChessSessionState& state, int roleId);
    static bool canGrantPiece(
        const ChessSessionState& state,
        const ChessGameContent& content,
        int roleId);
    static int grantPiece(
        ChessSessionState& state,
        const ChessGameContent& content,
        int roleId,
        std::vector<ChessSemanticEvent>& events,
        int eventValue = 0,
        int star = 1);
    static int grantEquipment(
        ChessSessionState& state,
        int itemId,
        std::vector<ChessSemanticEvent>& events);
    static void upgradePiece(
        ChessSessionState& state,
        const ChessGameContent& content,
        int chessInstanceId,
        int newStar,
        std::vector<ChessSemanticEvent>& events);
};

}    //namespace KysChess

#endif // KYS_SRC_CHESS_MANAGEMENT_RULES_H
