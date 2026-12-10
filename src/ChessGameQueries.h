#ifndef KYS_SRC_CHESS_GAME_QUERIES_H
#define KYS_SRC_CHESS_GAME_QUERIES_H

#include "ChessCatalogQueries.h"
#include "ChessGameContent.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace KysChess
{

struct ChessRoleCopiesAnalysis
{
    std::array<int, 4> copiesByStar{ };
    int ownedCopies{ };
    int highestStar{ };
};

ChessRoleCopiesAnalysis queryChessRoleCopies(const ChessSessionState& state, int roleId);

struct ChessShopTierOddsAnalysis
{
    int tier{ };
    int configuredWeight{ };
    double probability{ };
    std::vector<int> availableRoleIds;
};

struct ChessShopOddsAnalysis
{
    int level{ };
    int totalEffectiveWeight{ };
    std::vector<ChessShopTierOddsAnalysis> tiers;
    std::string poolNote;
};

struct ChessShopPurchaseSynergyAnalysis
{
    int comboId = -1;
    std::string name;
    int current{ };
    int afterPurchase{ };
};

enum class ChessProjectedPurchaseResult
{
    BenchFull,
    AddOneStar,
    Merge,
};

struct ChessShopSlotAnalysis
{
    struct CopiesByStar
    {
        int star{ };
        int count{ };
    };

    int slot{ };
    bool occupied{ };
    int roleId = -1;
    int cost{ };
    int shopTier{ };
    int ownedCopies{ };
    std::vector<CopiesByStar> copiesByStar;
    ChessRuleErrorCode purchaseError = ChessRuleErrorCode::None;
    int goldCost{ };
    int projectedGoldAfter{ };
    ChessProjectedPurchaseResult projectedResult = ChessProjectedPurchaseResult::BenchFull;
    int projectedResultStar = 1;
    std::vector<ChessShopPurchaseSynergyAnalysis> synergies;
    double levelTierProbability{ };
};

struct ChessShopAnalysis
{
    int money{ };
    int level{ };
    std::vector<ChessShopSlotAnalysis> slots;
    ChessShopOddsAnalysis odds;
};

struct ChessInstanceAnalysis
{
    ChessSessionPiece piece;
    int tier{};
    int luckChancePercent{ };
    ChessCalculatedStats currentStats;
    int oneStarEquivalentCopies{ };
    int sameStarCopies{ };
    int copiesRequiredForNextStar{ };
    std::vector<ChessEquipmentInstance> equipment;
    std::vector<ChessComboMetadata> synergyContributions;
};

struct ChessBanTierGroup
{
    int cost{ };
    std::vector<int> roleIds;
};

struct ChessBanAnalysis
{
    int currentBanCount{ };
    int maximumBanCount{ };
    int remainingBanCapacity{ };
    std::vector<ChessBanTierGroup> currentBansByCost;
    std::vector<ChessBanTierGroup> eligibleBansByCost;
    std::string effectTiming;
    std::string forcedPhaseNote;
};

ChessShopOddsAnalysis queryChessShopOdds(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int level);
ChessShopSlotAnalysis queryChessShopSlot(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int slot);
ChessShopAnalysis queryChessShop(
    const ChessSessionState& state,
    const ChessGameContent& content);
ChessInstanceAnalysis queryChessInstance(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int chessInstanceId);
ChessBanAnalysis queryChessBans(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::vector<ChessLegalActionDescriptor>& legalActions);

}    // namespace KysChess

#endif // KYS_SRC_CHESS_GAME_QUERIES_H
