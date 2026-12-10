#ifndef KYS_SRC_CHESS_BATTLE_RESULT_MODEL_H
#define KYS_SRC_CHESS_BATTLE_RESULT_MODEL_H

#include "BattlePostBattleSummary.h"
#include "BattleReport.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessTalent.h"

namespace KysChess
{
struct ChessBattleResultUnit
{
    BattlePostBattleUnitSummary unit;
    int damageDealt{};
    int damageTaken{};
    int healingDone{};
    int kills{};
    int dps{};
    std::string weaponName;
    std::string armorName;
    std::array<std::string, 2> skillNames;
    std::array<int, 2> skillDamage{};
};

struct ChessBattleResultTeam
{
    std::vector<ChessBattleResultUnit> units;
    std::vector<ChessComboMetadata> synergies;
    std::optional<ChessTalentId> talent;
    std::string neigongNames;
    int damageDealt{};
    int survivors{};
};

// Preserve starting-lineup combos and player identity; post-battle survivor count does not alter the combo summary.
std::array<ChessBattleResultTeam, 2> buildChessBattleResultTeams(
    const BattlePostBattleSummary& summary,
    const BattleReport& report,
    const PreparedChessBattle& prepared,
    const ChessGameContent& content,
    const std::array<std::optional<ChessTalentId>, 2>& talents);
}

#endif // KYS_SRC_CHESS_BATTLE_RESULT_MODEL_H
