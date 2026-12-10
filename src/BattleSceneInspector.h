#ifndef KYS_SRC_BATTLE_SCENE_INSPECTOR_H
#define KYS_SRC_BATTLE_SCENE_INSPECTOR_H

#include "BattleSceneControls.h"
#include "ChessGlossaryUi.h"
#include "Color.h"

#include <span>

class BattleReport;

namespace KysChess
{
class ChessGameContent;
namespace Battle
{
struct BattleRuntimeState;
}
}

struct BattleScenePieceHitTarget
{
    int unitId{ };
    UiFloatRect frame{ };
};

int battleScenePieceAtPoint(std::span<const BattleScenePieceHitTarget> targets, UiPoint point);
void drawBattleScenePieceOutline(UiFloatRect frame, Color color);

std::vector<KysChess::ChessTermMark> drawBattleSceneInspector(
    const KysChess::Battle::BattleRuntimeState& runtime,
    const KysChess::ChessGameContent& content,
    const BattleReport& report,
    std::span<const BattleScenePieceHitTarget> targets,
    int inspectedUnitId,
    BattleInspectorLayout& layout,
    int uiWidth,
    bool showIdleHint = true);

#endif // KYS_SRC_BATTLE_SCENE_INSPECTOR_H
