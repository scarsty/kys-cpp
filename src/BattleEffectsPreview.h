#pragma once

#include "BattleStatusVfx.h"
#include "BattleFogOfWar.h"
#include "UiFlow.h"
#include <map>

namespace KysChess { class ChessGameContent; struct ChessMagicDefinition; }
class Button;

class BattleEffectsPreview final : public UiScreen<int>
{
public:
    explicit BattleEffectsPreview(const KysChess::ChessGameContent& content, int initialSkillId = -1);
    [[nodiscard]] UiTask<void> playback(UiFlow& ui);

private:
    enum class Mode { Melee, MeleeUltimate, Single, MultiHit, Crowd };
    void drawBackground() override;
    void reset();
    void advance();
    void step();
    int pageCount() const;
    void drawProjectile(const KysChess::ChessMagicDefinition& magic, int x, int y);
    void drawCrowd();
    void setMode(Mode mode);
    std::vector<int> skills_;
    struct PreviewCast { int roleId{}, magicId{}; bool melee{}; };
    std::vector<PreviewCast> casts_;
    std::map<int, std::array<int, 5>> fight_frames_;
    BattleFogOfWar lighting_;
    const KysChess::ChessGameContent& content_;
    BattleStatusVfx statuses_;
    int page_{};
    int frame_{};
    bool paused_{};
    bool statusMode_{};
    int speedIndex_ = 1;
    int playbackTick_{};
    Mode mode_ = Mode::Single;
    std::array<Button*, 5> mode_buttons_{};
};

[[nodiscard]] UiTask<void> showBattleEffectsPreview(UiFlow& ui, int initialSkillId = -1);
