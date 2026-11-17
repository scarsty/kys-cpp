#pragma once

#include "BattleStatusVfx.h"
#include "UiFlow.h"

namespace KysChess { class ChessGameContent; struct ChessMagicDefinition; }
class Button;

class BattleEffectsPreview final : public UiScreen<int>
{
public:
    explicit BattleEffectsPreview(const KysChess::ChessGameContent& content);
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
    const KysChess::ChessGameContent& content_;
    BattleStatusVfx statuses_;
    int page_{};
    int frame_{};
    bool paused_{};
    bool statusMode_{};
    Mode mode_ = Mode::Single;
    std::array<Button*, 5> mode_buttons_{};
};

[[nodiscard]] UiTask<void> showBattleEffectsPreview(UiFlow& ui);
