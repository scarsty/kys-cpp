#ifndef KYS_SRC_CHESS_COMBO_H
#define KYS_SRC_CHESS_COMBO_H

#include "ChessBattleEffectTypes.h"
#include "ChessDiagnostics.h"
#include "ChessNonBattleRules.h"
#include "battle/ChessComboResolver.h"

#include <set>
#include <span>
#include <string>
#include <vector>

namespace KysChess
{

class ChessGameContent;
struct ResolvedChessCombo;
struct ChessSessionState;

struct ComboThreshold
{
    int count;
    std::string name;
    std::vector<EffectRule> rules;
    std::vector<ChessNonBattleRule> managementRules;
    std::vector<GameplayEffect> effects;
};

struct ComboDef
{
    int id;
    std::string name;
    std::vector<int> memberRoleIds;
    std::vector<ComboThreshold> thresholds;
    bool isAntiCombo = false;
    bool starSynergyBonus = false;
    bool isNpcOnly = false;
    int iconId{};
};

struct ChessComboProgress
{
    std::set<int> memberRoleIds;
    int physicalCount{};
    int effectiveCount{};
    int activeThresholdIndex = -1;
    int nextThresholdIndex = -1;
    int displayTargetCount{};
    bool active = false;
    bool isAntiCombo = false;
    bool starSynergyBonus = false;
    std::vector<ResolvedChessComboContribution> contributions;
    std::vector<int> requiredCounts;
};

ChessComboModifiers chessComboModifiers(
    const ChessSessionState& state,
    const ChessGameContent& content);

std::vector<ComboDef> loadChessCombos(
    const std::string& path,
    const ChessTextConverter& toTraditional,
    const ChessDiagnosticSink& diagnostics);

ChessComboProgress evaluateChessComboProgress(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const ComboDef& combo);

std::vector<ResolvedChessCombo> resolveChessRosterCombos(
    const ChessGameContent& content, std::span<const ChessComboResolverUnit> units,
    const ChessComboModifiers& modifiers);

std::vector<ChessComboProgress> evaluateChessComboProgresses(
    const ChessSessionState& state,
    const ChessGameContent& content);

ChessComboProgress chessComboProgress(
    const ComboDef& combo,
    const ResolvedChessCombo& resolved);

std::string formatChessComboProgressCount(const ChessComboProgress& progress);

bool chessRosterHasActiveManagementRule(
    const ChessSessionState& state,
    const ChessGameContent& content,
    ChessNonBattleRuleKind kind);

struct ChessComboGoldBonus
{
    int amount{};
    int sourceComboId = -1;

    bool operator==(const ChessComboGoldBonus&) const = default;
};

ChessComboGoldBonus resolveChessComboGoldBonus(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::set<int>& survivingChessInstanceIds);

int calculateChessComboGoldBonus(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::set<int>& survivingChessInstanceIds);

}  // namespace KysChess

#endif // KYS_SRC_CHESS_COMBO_H
