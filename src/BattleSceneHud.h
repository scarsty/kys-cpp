#ifndef KYS_SRC_BATTLE_SCENE_HUD_H
#define KYS_SRC_BATTLE_SCENE_HUD_H

#include "Engine.h"
#include "battle/BattleRuntimeSession.h"

#include <vector>

struct BattleSceneHudControlState
{
    bool isFormationPreview = false;
    int playbackSpeed = 0;
    bool paperView = false;
    bool canPaperView = false;
    bool cameraAutoCenter = false;
    bool paused = false;
    bool canPause = false;
    bool battleEnded = false;
};

namespace BattleSceneHud
{
void collectRoleStatusBars(
    const KysChess::Battle::BattleRuntimeUnit& unit,
    double x,
    double statusBarY,
    const KysChess::Battle::BattleRuntimeSession* session,
    std::vector<Engine::SquareTextureDraw>& draws);

void drawBattleClockPanel(int battleFrame, double presentedFps);
void drawBattleControls(const BattleSceneHudControlState& state);
}

#endif // KYS_SRC_BATTLE_SCENE_HUD_H
