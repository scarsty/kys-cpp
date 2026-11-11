#pragma once
#include "UiOutput.h"

#include "ChessBattleResultModel.h"
#include "UiControls.h"
#include "UiScreen.h"

class BattleStatsView : public UiScreen<int>
{
public:
  BattleStatsView();
  ~BattleStatsView() override;
  void setupPostBattle(const BattlePostBattleSummary &summary, const BattleReport &report,
                       const KysChess::ChessGameContent &content, const KysChess::PreparedChessBattle &prepared,
                       const std::array<std::optional<KysChess::ChessTalentId>, 2> &talents, std::string context);

  void draw() override;
  void layout() override;
  void drawBackground() override;

private:
    UiTask<void> selectAction(UiFlow ui, int action);
    SDL_Rect actionRect(int action) const;
    void drawTeam(int side, SDL_Rect frame);
    void drawTeamSummary(int side, SDL_Rect frame);

    BattlePostBattleSummary summary_;
    const BattleReport* report_{ };
    const KysChess::ChessGameContent* content_{ };
    std::array<KysChess::ChessBattleResultTeam, 2> teams_;
    std::string context_;
    Texture* background_{ };
    std::shared_ptr<UiFocusGroup> actions_;
    std::array<std::shared_ptr<UiRegion>, 2> buttons_;
};
