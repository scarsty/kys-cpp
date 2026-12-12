#ifndef KYS_SRC_CHESS_PROGRESSION_PLAN_H
#define KYS_SRC_CHESS_PROGRESSION_PLAN_H

#include "BiomeKit.h"
#include "ChessGameContent.h"
#include "ChessSessionTypes.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace KysChess
{

enum class ChessStageThemeId : std::uint8_t
{
    LeiguSpring,
    JiangnanRiverside,
    SongshanAutumn,
    SnowPeak,
    PalaceFinale,
    SanctumGauntlet,
    PeachValley,
    StarTerrace,
};

struct ChessStageThemeInfo
{
    ChessStageThemeId id{};
    std::string_view title;
    std::string_view venueName;
    std::string_view summary;
    int hubSubMapId{};
    BiomeThemeOverride battleBiomeTheme{};
    std::uint8_t accentR{};
    std::uint8_t accentG{};
    std::uint8_t accentB{};
};

enum class ChessProgressionRewardKind : std::uint8_t
{
    Equipment,
    TalentEquipment,
    Neigong,
    ForcedBan,
    DivineWeaponShop,
};

struct ChessProgressionRewardTag
{
    ChessProgressionRewardKind kind{};
    int minTier{};
    int maxTier{};
    int count{};
    int extraCost{};
    std::string shortLabel;
    std::string detail;
};

// DAG-ready node representation: linear campaigns use one outgoing edge per node;
// future Hard-mode branching populates multiple nextNodeIds and non-zero lane values.
struct ChessProgressionNode
{
    int id{};
    int fightNumber{};    // 1-based fight number
    int actIndex{};       // 0-based act index
    int stageInAct{};     // 0-based index within the act
    int lane{};           // 0 for linear spine; negative/positive for future branch lanes
    std::vector<int> nextNodeIds;

    bool isMilestone{};   // Periodic "boss" / checkpoint fight
    bool isFinal{};       // Final fight of the campaign
    bool noEnemySynergy{};

    int enemyCount{};
    int enemyMinStar{};
    int enemyMaxStar{};
    int enemyMinTier{};
    int enemyMaxTier{};
    int enemyEquipmentCount{};
    int enemyEquipmentMaxTier{};
    bool enemyDualEquipment{};

    int baseGold{};
    int experience{};
    std::vector<ChessProgressionRewardTag> rewards;
    ChessStageThemeId theme{};
};

struct ChessProgressionAct
{
    int actIndex{};
    std::string title;
    std::string venueName;
    ChessStageThemeId theme{};
    std::vector<int> nodeIds;
};

struct ChessProgressionRoadmap
{
    int currentNodeId{};
    bool campaignComplete{};
    std::vector<ChessProgressionAct> acts;
    std::vector<ChessProgressionNode> nodes;

    const ChessProgressionNode* node(int id) const;
    const ChessProgressionNode* currentNode() const;
    const ChessProgressionAct* currentAct() const;
};

struct ChessBattleVisualTheme
{
    BiomeThemeOverride biomeTheme = BiomeThemeOverride::None;
    bool milestone{};
};

const ChessStageThemeInfo& chessStageThemeInfo(ChessStageThemeId theme);
ChessStageThemeId chessStageThemeForAct(int actIndex, int totalActs);
ChessStageThemeId chessStageThemeForFight(int fightIndex, const BalanceConfig& balance);
ChessBattleVisualTheme chessBattleThemeForSession(
    const ChessSessionState& state,
    const ChessGameContent& content);
ChessProgressionRoadmap buildChessProgressionRoadmap(
    const ChessSessionState& state,
    const ChessGameContent& content);

}    // namespace KysChess

#endif    // KYS_SRC_CHESS_PROGRESSION_PLAN_H
