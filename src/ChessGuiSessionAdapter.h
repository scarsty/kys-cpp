#ifndef KYS_SRC_CHESS_GUI_SESSION_ADAPTER_H
#define KYS_SRC_CHESS_GUI_SESSION_ADAPTER_H

#include "UiFlow.h"

#include "ChessContextMenu.h"
#include "ChessGameSession.h"
#include "ChessGuiBattleFlow.h"
#include "ChessPreparationScreen.h"

namespace KysChess
{

class ChessPreparationScreen;
class ChessOfflineBattleScreenNode;

class ChessGuiSessionAdapter
{
    friend class ChessPreparationScreen;
    friend class ChessOfflineBattleScreenNode;

  public:
    explicit ChessGuiSessionAdapter(ChessGameSession& session,
                                    std::array<std::optional<ChessTalentId>, 2> teamTalents = {})
        : session_(session), teamTalents_(teamTalents)
    {
    }

    ChessActionResult submitAction(const ChessAction& action)
    {
        return session_.beginAction(action);
    }

    [[nodiscard]] UiTask<void> runPreparedBattle(UiFlow& ui)
    {
        co_await drainPreparedBattle(ui);
    }

    [[nodiscard]] UiTask<void> showContextMenu(UiFlow& ui);
    [[nodiscard]] UiTask<void> showSystemMenu(UiFlow& ui);

private:
    [[nodiscard]] UiTask<bool> openPreparationCommand(UiFlow& ui, ChessContextMenuAction command);
    ChessActionResult submitGuiAction(UiFlow& ui, const ChessAction& action);
    [[nodiscard]] UiTask<void> showBanManagement(UiFlow& ui);
    [[nodiscard]] UiTask<bool> chooseForcedBans(UiFlow& ui);
    [[nodiscard]] UiTask<void> showEquipmentMenu(UiFlow& ui);
    [[nodiscard]] UiTask<void> showEquipmentInventory(UiFlow& ui);
    [[nodiscard]] UiTask<void> chooseEquipment(UiFlow& ui, const ChessLegalActionDescriptor& descriptor);
    [[nodiscard]] UiTask<void> chooseLegendary(UiFlow& ui, const ChessLegalActionDescriptor& descriptor);
    [[nodiscard]] UiTask<void> showOverviewMenu(UiFlow& ui);
    [[nodiscard]] UiTask<void> showOfflineBattle(UiFlow& ui);
    [[nodiscard]] UiTask<bool> runSystemMenu(UiFlow& ui);
    [[nodiscard]] UiTask<void> showEnemyReroll(UiFlow& ui);
    [[nodiscard]] UiTask<void> viewCombos(UiFlow& ui);
    [[nodiscard]] UiTask<void> viewChessPool(UiFlow& ui,
        std::vector<ChessSelectionHeaderTab> headerTabs = {}, std::optional<int>* selectedHeaderTab = nullptr,
        ChessSelectionPosition* position = nullptr);
    [[nodiscard]] UiTask<void> viewNeigong(UiFlow& ui,
        std::vector<ChessSelectionHeaderTab> headerTabs = {}, std::optional<int>* selectedHeaderTab = nullptr,
        ChessSelectionPosition* position = nullptr);
    [[nodiscard]] UiTask<void> viewEffects(UiFlow& ui,
        std::vector<ChessSelectionHeaderTab> headerTabs = {}, std::optional<int>* selectedHeaderTab = nullptr,
        ChessSelectionPosition* position = nullptr);
    [[nodiscard]] UiTask<void> showGameGuide(UiFlow& ui);
    [[nodiscard]] UiTask<void> showSystemSettings(UiFlow& ui);
    [[nodiscard]] UiTask<void> chooseChallenge(UiFlow& ui, const ChessLegalActionDescriptor& descriptor);
    [[nodiscard]] UiTask<void> chooseReward(UiFlow& ui, const ChessLegalActionDescriptor& descriptor);
    [[nodiscard]] UiTask<void> chooseMap(UiFlow& ui, const ChessLegalActionDescriptor& descriptor);
    [[nodiscard]] UiTask<void> drainPreparedBattle(UiFlow& ui);
    [[nodiscard]] UiTask<void> drainRewards(UiFlow& ui, bool stopBeforeForcedBan = false);

    ChessGameSession& session_;
    std::array<std::optional<ChessTalentId>, 2> teamTalents_;
    std::unique_ptr<ChessPreparationScreen> preparation_;
};

}    //namespace KysChess

#endif // KYS_SRC_CHESS_GUI_SESSION_ADAPTER_H
