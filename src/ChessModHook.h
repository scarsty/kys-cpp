#ifndef KYS_SRC_CHESS_MOD_HOOK_H
#define KYS_SRC_CHESS_MOD_HOOK_H

#include "UiFlow.h"
#include "Scene.h"

#include "ChessBalance.h"

#include <string>
#include <memory>

class Save;

namespace KysChess
{

class ChessGameSession;
class ChessGuiSessionAdapter;
struct ChessSaveSceneState;
struct ChessSessionCheckpoint;

class ChessMod
{
public:
    explicit ChessMod(ChessGameSession& session);
    ~ChessMod();

    [[nodiscard]] UiTask<bool> onSubSceneEntrance(UiFlow& ui, int submapId);
    [[nodiscard]] UiTask<bool> interact(UiFlow& ui, int submapId);
    bool blockExit(int submapId) const;
    [[nodiscard]] UiTask<void> showContextMenu(UiFlow& ui);
    [[nodiscard]] UiTask<void> showSystemMenu(UiFlow& ui);

private:
    ChessGameSession& session_;
    std::unique_ptr<ChessGuiSessionAdapter> gui_;
};

class ChessModHook
{
public:
    static void initializeSaveState(::Save& save);
    static ChessSaveSceneState initialSaveSceneState();
    static SceneEntry startNewGame(Difficulty difficulty, ChessTalentId talent);
    static bool canSaveCheckpoint();
    static ChessSessionCheckpoint exportCheckpoint();
    static bool isCheckpointReadable(
        const ChessSessionCheckpoint& checkpoint,
        std::string& error);
    static bool importCheckpoint(const ChessSessionCheckpoint& checkpoint, ::Save& save);
};

}    // namespace KysChess

#endif // KYS_SRC_CHESS_MOD_HOOK_H
