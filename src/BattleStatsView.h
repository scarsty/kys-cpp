#ifndef KYS_SRC_BATTLE_STATS_VIEW_H
#define KYS_SRC_BATTLE_STATS_VIEW_H

#include "ChessBattleResultModel.h"
#include "UiControls.h"
#include "UiScreen.h"

class BattleStatsView final : public UiScreen<int>
{
public:
    BattleStatsView(BattlePostBattleSummary summary, const BattleReport& report,
        const KysChess::ChessGameContent& content, const KysChess::PreparedChessBattle& prepared,
        const std::array<std::optional<KysChess::ChessTalentId>, 2>& talents, std::string context);
    ~BattleStatsView() override;

private:
    void draw() override;
    void layout() override;
    void drawBackground() override;

    UiTask<void> selectAction(UiFlow ui, int action);
    UiRect actionRect(int action) const;
    void drawTeam(int side, UiRect frame);
    void drawTeamSummary(int side, UiRect frame);

    BattlePostBattleSummary summary_;
    const BattleReport& report_;
    const KysChess::ChessGameContent& content_;
    std::array<KysChess::ChessBattleResultTeam, 2> teams_;
    std::string context_;
    Texture* background_{};
    UiFocusGroup* actions_{};
    std::array<UiRegion*, 2> buttons_;
};

#endif // KYS_SRC_BATTLE_STATS_VIEW_H
