#ifndef KYS_SRC_CHESS_STANDALONE_BATTLE_H
#define KYS_SRC_CHESS_STANDALONE_BATTLE_H

#include "ChessGameSession.h"
#include "Types.h"

#include <cstdint>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace KysChess
{

struct ChessPvpComposition;

struct ChessStandaloneBattlePiece
{
    int roleId = -1;
    int star = 1;
    int weaponItemId = -1;
    int armorItemId = -1;
    int chessInstanceId = -1;
    int fightsWon{};
    int amplifiedGrowthPercent{};
    int openingMp{};
    Battle::BattleStrengthening openingStrengthening{};
    std::optional<Battle::BattleLethalRecovery> lethalRecovery;
    int openingStatusShield{};
    std::optional<int> tier;
};

struct ChessStandaloneBattleTeam
{
    std::vector<ChessStandaloneBattlePiece> pieces;
    std::vector<int> formationSlots;
    std::set<int> obtainedNeigongIds;
    ChessComboModifiers comboModifiers;
};

ChessStandaloneBattleTeam chessStandaloneBattleTeam(
    const ChessPvpComposition& composition);

struct ChessStandaloneBattleRequest
{
    std::string stableBattleId = "standalone";
    std::uint64_t rootSeed = 1;
    std::optional<int> mapId;
    std::optional<std::uint32_t> battleSeed;
    std::array<ChessStandaloneBattleTeam, 2> teams;
    ChessSessionOptions options;
    PreparedChessBattleLayout layout = PreparedChessBattleLayout::Standard;
};

struct ChessStandaloneBattleBuild
{
    std::shared_ptr<const ChessGameContent> content;
    PreparedChessBattle preparedBattle;
    ChessSessionOptions options;
    std::uint64_t rootSeed{};

    std::unique_ptr<ChessGameSession> createSession() &&;
};

class ChessStandaloneBattle
{
public:
    static std::optional<ChessStandaloneBattleBuild> prepare(
        std::shared_ptr<const ChessGameContent> content,
        const ChessStandaloneBattleRequest& request,
        std::string& error);
};

}

#endif // KYS_SRC_CHESS_STANDALONE_BATTLE_H
