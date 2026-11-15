#pragma once

#include "BattleStatusVfx.h"
#include "UiFlow.h"

namespace KysChess { class ChessGameContent; }

class BattleEffectsPreview final : public UiScreen<int>
{
public:
    explicit BattleEffectsPreview(const KysChess::ChessGameContent& content);
    [[nodiscard]] UiTask<void> playback(UiFlow& ui);

private:
    void drawBackground() override;
    void reset();
    void advance();
    void step();
    void drawProjectile(int skillId, int magicType, int x, int y);
    std::vector<int> skills_;
    const KysChess::ChessGameContent& content_;
    BattleStatusVfx statuses_;
    int page_{};
    int frame_{};
    bool paused_{};
    bool statusMode_{};
};

[[nodiscard]] UiTask<void> showBattleEffectsPreview(UiFlow& ui);
