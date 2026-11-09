#pragma once
#include "UiOutput.h"

#include "ChessBattleResultModel.h"
#include "Widget.h"

class BattleStatsView : public Widget
{
public:
    enum class Command
    {
        OpenLog,
        Continue
    };
    UiOutput<Command>& commands()
    {
        return commands_;
    }
    ~BattleStatsView() override;
    void setupPostBattle(
        const BattlePostBattleSummary& summary,
        const BattleReport& report,
        const KysChess::ChessGameContent& content,
        const KysChess::PreparedChessBattle& prepared,
        const std::array<std::optional<KysChess::ChessTalentId>, 2>& talents,
        std::string context);

    void draw() override;
    void onEvent(EngineEvent& event) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onPointerInputReset() override;

private:
    void activate(int action);
    int hit(SDL_FPoint position) const;
    SDL_Rect actionRect(int action) const;
    void drawTeam(int side, SDL_Rect frame);
    void drawTeamSummary(int side, SDL_Rect frame);

    BattlePostBattleSummary summary_;
    const BattleReport* report_{};
    const KysChess::ChessGameContent* content_{};
    std::array<KysChess::ChessBattleResultTeam, 2> teams_;
    std::string context_;
    Texture* background_{};
    UiOutput<Command> commands_;
    int pressed_ = -1;
    int focused_{};
    bool keyboardReleaseArmed_ = false;
    bool gamepadReleaseArmed_ = false;
};
