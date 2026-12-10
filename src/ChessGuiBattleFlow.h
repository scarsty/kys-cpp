#ifndef KYS_SRC_CHESS_GUI_BATTLE_FLOW_H
#define KYS_SRC_CHESS_GUI_BATTLE_FLOW_H

#include "ChessSessionTypes.h"
#include "Point.h"

#include <cassert>
#include <cstdint>
#include <optional>
#include <utility>

namespace KysChess
{

struct ChessGuiInitialBattleCameraCenter
{
    Point grid;
    Pointf world;
};

template <typename Units, typename GridToWorld>
ChessGuiInitialBattleCameraCenter chessGuiInitialBattleCameraCenter(
    const Units& units,
    GridToWorld&& gridToWorld)
{
    Point total;
    int allyCount{};
    for (const auto& unit : units)
    {
        if (unit.team == 0)
        {
            total += unit.grid;
            ++allyCount;
        }
    }
    assert(allyCount > 0);
    const Point grid{total.x / allyCount, total.y / allyCount};
    return {
        grid,
        std::forward<GridToWorld>(gridToWorld)(grid.x, grid.y),
    };
}

inline bool captureChessGuiBattleCompletion(
    std::optional<ChessActionResult>& destination,
    std::optional<ChessActionResult>& source,
    Battle::BattleOutcome outcome,
    int& presentationResult)
{
    if (!source)
    {
        return false;
    }

    assert(!destination);
    assert(outcome != Battle::BattleOutcome::InProgress);
    const int canonicalResult = outcome == Battle::BattleOutcome::PlayerVictory ? 0 : 1;
    assert(presentationResult == -1 || presentationResult == canonicalResult);

    destination.emplace(std::move(*source));
    source.reset();
    presentationResult = canonicalResult;
    return true;
}

inline bool chessGuiBattleReadyForPostBattle(
    bool completedSceneRun,
    const std::optional<ChessActionResult>& completedAction)
{
    if (!completedSceneRun)
    {
        return false;
    }
    assert(completedAction);
    return completedAction.has_value();
}

}

#endif // KYS_SRC_CHESS_GUI_BATTLE_FLOW_H
