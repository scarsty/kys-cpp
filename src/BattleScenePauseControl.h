#ifndef KYS_SRC_BATTLE_SCENE_PAUSE_CONTROL_H
#define KYS_SRC_BATTLE_SCENE_PAUSE_CONTROL_H

#include <string_view>

struct BattleScenePaperCameraDefaults
{
    float distance{};
    float height{};
};

bool battleSceneCanTogglePause(int battleResult);
int nextBattleSpeedSetting(int currentBattleSpeed);
std::string_view battleSpeedDisplayText(int battleSpeed);
bool battleSceneInitialPaperView(bool paperBattleViewSetting, bool positionSwapEnabled);
std::string_view battlePaperViewDisplayText(bool paperView);
std::string_view battleCameraModeDisplayText(bool autoCenter);
bool battlePaperCameraAutoCenterAfterEntry();
BattleScenePaperCameraDefaults battleScenePaperCameraDefaults();

#endif // KYS_SRC_BATTLE_SCENE_PAUSE_CONTROL_H
