#ifndef KYS_SRC_CHESS_SESSION_CHECKPOINT_H
#define KYS_SRC_CHESS_SESSION_CHECKPOINT_H

#include "GameVersion.h"

#include "ChessReplayJson.h"
#include "ChessReplayTypes.h"
#include "ChessRunRandom.h"

#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace KysChess
{

class ChessGameContent;
class ChessGameSession;

enum class ChessCheckpointError
{
    None,
    Malformed,
    IncompatibleGameVersion,
    IncompatibleContent,
    UnrepresentableSnapshot,
    UnstableBoundary,
};

std::string_view chessCheckpointErrorDescription(ChessCheckpointError error);

struct ChessSessionCheckpointData
{
    ChessReplayData replay;
    ChessSessionState state;
    ChessRunRandomState random;
    std::string snapshot_hash;
    std::uint64_t save_revision{};
    std::string label;
};

struct ChessSessionCheckpoint
{
    ChessReplay replay;
    ChessSessionState state;
    ChessRunRandomState random;
    ChessSha256 snapshotHash{};
    std::uint64_t saveRevision{};
    std::string label;

    const std::string& gameVersion() const { return replay.header.gameVersion; }

    static ChessSessionCheckpoint capture(
        const ChessGameSession& session,
        std::uint64_t saveRevision,
        std::string label = {});
    ChessCheckpointError restore(ChessGameSession& session) const;

    ChessSessionCheckpointData toData() const;
    static std::optional<ChessSessionCheckpoint> fromData(
        const ChessSessionCheckpointData& data,
        ChessCheckpointError& error);
    std::string serializeJson() const;
    static std::optional<ChessSessionCheckpoint> parseJson(
        std::string_view json,
        ChessCheckpointError& error);
};

inline bool chessCheckpointVersionCompatible(
    const ChessSessionCheckpoint& checkpoint,
    std::string_view currentVersion)
{
    return chessGameVersionsCompatible(checkpoint.gameVersion(), currentVersion);
}

struct ChessSaveSceneState
{
    int inSubMap{};
    int subMapX{};
    int subMapY{};
    int faceTowards{};
    std::optional<std::set<int>> favoriteRoleIds;
};

struct ChessSaveSlotData
{
    ChessSaveSceneState scene;
    ChessSessionCheckpointData checkpoint;
};

struct ParsedChessSavePayload
{
    ChessSessionCheckpoint checkpoint;
    std::optional<ChessSaveSceneState> scene;
};

std::optional<ParsedChessSavePayload> parseChessSavePayload(
    std::string_view payload,
    ChessCheckpointError& error);

}

#endif // KYS_SRC_CHESS_SESSION_CHECKPOINT_H
