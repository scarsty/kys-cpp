#ifndef KYS_SRC_CHESS_CATALOG_QUERIES_H
#define KYS_SRC_CHESS_CATALOG_QUERIES_H

#include "ChessEffectDescription.h"
#include "ChessGameContent.h"
#include "ChessSessionTypes.h"
#include "battle/BattleAttackForm.h"

#include <array>
#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace KysChess
{

namespace Battle
{
struct BattleInitializationRoleDelta;
}

enum class ChessStatCalculationScope
{
    BaseRole,
    StarAndFightWins,
    EquipmentBaseStats,
    InitializedCombat,
};

struct ChessCalculatedStats
{
    int maxHp{};
    int maxMp{};
    int attack{};
    int defence{};
    int speed{};
    int fist{};
    int sword{};
    int knife{};
    int unusual{};
    int hiddenWeapon{};

    auto operator<=>(const ChessCalculatedStats&) const = default;
};

struct ChessPieceStatBreakdown
{
    ChessCalculatedStats total;
    ChessCalculatedStats fightWinGrowth;
};

struct ChessAbilityStarPower
{
    int star{};
    int power{};

    auto operator<=>(const ChessAbilityStarPower&) const = default;
};

struct ChessAbilityMetadata
{
    int magicId = -1;
    std::string name;
    std::vector<ChessAbilityStarPower> powerByStar;
    std::string shape;
    int selectDistance{};
    ChessAnnotatedText geometry;
    RenderedEffectDescription effects;
    std::string effectNote;
    Battle::BattleAttackForm form{};
    double attackReachPixels{};
    bool ultimate{};
    int magicType{};
    int attackIntervalFrames{};
    double attackSpeed{};
    int attackSpeedEffectiveSpeed{};
    int attackSpeedBonusPct{};
    std::optional<double> dashAttackSpeed;
};

struct ChessAbilityLoadout
{
    std::array<int, 2> equipmentItemIds{-1, -1};
    std::vector<std::span<const EffectRule>> activeComboRules;
    const std::set<int>* neigongIds{};
    std::optional<ChessCalculatedStats> stats;
    bool statsIncludeLoadoutBonuses = false;
    std::optional<int> attackSpeedBonusPct;
    std::optional<bool> dashAttackEnabled;
};

struct ChessRoleMetadata
{
    int roleId = -1;
    std::string name;
    int cost{};
    ChessCalculatedStats baseStats;
    std::vector<ChessAbilityMetadata> abilities;
    std::vector<std::string> combos;
};

struct ChessEquipmentCharacterBonusMetadata
{
    std::vector<int> roleIds;
    std::vector<std::string> roles;
    RenderedEffectDescription effects;
    std::vector<std::string> countsAsCombos;
};

struct ChessEquipmentMetadata
{
    int itemId = -1;
    std::string name;
    int tier{};
    int equipType{};
    RenderedEffectDescription specialEffects;
    std::vector<std::string> countsAsCombos;
    std::vector<ChessEquipmentCharacterBonusMetadata> characterBonuses;
    std::string comboCountingNote;
};

enum class ChessEffectCatalogSource
{
    Magic,
    Equipment,
    EquipmentSynergy,
    Neigong,
    ComboThreshold,
};

struct ChessEffectCatalogEntry
{
    ChessEffectCatalogSource source{};
    int sourceId{};
    std::string sourceName;
    std::string sourceContext;
    std::size_t ruleOrdinal{};
    std::size_t sourceRuleCount{};
    RenderedEffectDescription effects;
};

struct ChessNamedId
{
    int id{};
    std::string name;
};

struct ChessComboThresholdMetadata
{
    int requiredCount{};
    std::string name;
    RenderedEffectDescription effects;
    bool active{};
};

struct ChessComboContributionMetadata
{
    int roleId = -1;
    std::string roleName;
    std::vector<int> unitIds;
    int countedStar = 1;
    int physicalPoints{};
    int starBonusPoints{};
    int effectivePoints{};
    bool naturalMember{};
    std::vector<ChessNamedId> equipmentSources;
    std::string explanation;
};

struct ChessComboMetadata
{
    int comboId = -1;
    std::string name;
    int physicalCount{};
    int effectiveCount{};
    int activeThresholdIndex = -1;
    int nextThresholdIndex = -1;
    bool active{};
    std::string progressCount;
    std::vector<std::string> members;
    std::vector<ChessComboThresholdMetadata> thresholds;
    std::vector<ChessComboContributionMetadata> contributions;
    std::string countExplanation;
};

struct ChessChallengeEnemyMetadata
{
    int roleId = -1;
    std::string name;
    int star = 1;
    std::optional<ChessEquipmentMetadata> weapon;
    std::optional<ChessEquipmentMetadata> armor;
};

struct ChessChallengeMetadata
{
    std::string name;
    std::string description;
    std::string summaryDescription;
    std::vector<ChessChallengeEnemyMetadata> enemies;
    std::vector<std::string> rewards;
};

std::string chessBattleMapDisplayName(const ChessGameContent& content, int mapId);
std::string chessItemDisplayName(const ChessGameContent& content, int itemId);

ChessCalculatedStats chessBaseRoleStats(const ChessRoleDefinition& role);
ChessCalculatedStats chessRoleStats(
    const ChessRoleDefinition& role,
    const ChessGameContent& content,
    int star,
    int fightsWon,
    int amplifiedGrowthPercent = 0,
    const FightWinGrowthRule& extraGrowth = {},
    std::optional<int> tier = std::nullopt);
ChessCalculatedStats chessPieceStats(
    const ChessGameContent& content,
    const ChessSessionPiece& piece,
    std::optional<int> tier = std::nullopt);
ChessPieceStatBreakdown chessPieceStatBreakdown(
    const ChessGameContent& content,
    const ChessSessionState& state,
    const ChessSessionPiece& piece);
ChessCalculatedStats chessPreparedUnitBaselineStats(
    const ChessGameContent& content,
    const PreparedChessBattleUnit& unit);
ChessCalculatedStats chessInitializedCombatStats(
    const Battle::BattleInitializationRoleDelta& initialized);
ChessCalculatedStats chessStatDelta(
    const ChessCalculatedStats& initialized,
    const ChessCalculatedStats& baseline);

const char* chessAttackFormLabel(Battle::BattleAttackForm form);
const char* chessMagicTypeLabel(int magicType);
int chessWeaponProficiency(const ChessCalculatedStats& stats, int magicType);
bool validateChessPoolAttackForms(const ChessGameContent& content, const ChessDiagnosticSink& diagnostics);
ChessAbilityMetadata chessAbilityMetadata(
    const ChessGameContent& content,
    const ChessMagicDefinition& magic,
    std::vector<ChessAbilityStarPower> powerByStar,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full,
    bool ultimate = false);
std::vector<ChessAbilityMetadata> chessAbilitiesForRoleStar(
    const ChessGameContent& content,
    const ChessRoleDefinition& role,
    int star,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full,
    const ChessAbilityLoadout& loadout = {},
    std::optional<int> tier = std::nullopt);
ChessRoleMetadata chessRoleMetadata(
    const ChessGameContent& content,
    int roleId,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full);
ChessEquipmentMetadata chessEquipmentMetadata(
    const ChessGameContent& content,
    int itemId,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full);
ChessComboMetadata chessComboMetadata(
    const ChessGameContent& content,
    const ComboDef& definition,
    int physicalCount,
    int effectiveCount,
    int activeThresholdIndex,
    int nextThresholdIndex,
    const std::vector<ResolvedChessComboContribution>& contributions,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full,
    std::span<const int> requiredCounts = {});
ChessChallengeMetadata chessChallengeMetadata(
    const ChessGameContent& content,
    const BalanceConfig::ChallengeDef& challenge);
const char* chessEffectCatalogSourceLabel(ChessEffectCatalogSource source);
std::vector<ChessEffectCatalogEntry> chessEffectCatalog(
    const ChessGameContent& content,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full);

}  // namespace KysChess

#endif // KYS_SRC_CHESS_CATALOG_QUERIES_H
