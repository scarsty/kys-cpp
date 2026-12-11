#ifndef KYS_SRC_CHESS_SUB_SCENE_CATALOG_H
#define KYS_SRC_CHESS_SUB_SCENE_CATALOG_H

#include "BiomeKit.h"
#include "ChessProgressionPlan.h"
#include "Point.h"

#include <optional>
#include <string_view>

namespace KysChess
{

struct ChessHubSceneLayout
{
    int submapId{};
    ChessStageThemeId theme{};
    std::string_view name;
    Point spawnPos{};
    Point hostPos{};
    Point rewardAnchor{};
    Point milestoneLeftAnchor{};
    Point milestoneRightAnchor{};
    Point walkableMin{};
    Point walkableMax{};
};

bool isChessHubSubMap(int submapId);
bool isCustomChessHubSubMap(int submapId);
const ChessHubSceneLayout* findChessHubScene(int submapId);
BiomeKitScenePlan buildCustomChessHubPlan(int submapId);
void applyChessHubOverlays(
    BiomeKitScenePlan& plan,
    int submapId,
    const ChessProgressionNode* nextNode,
    bool campaignComplete);

}    // namespace KysChess

#endif    // KYS_SRC_CHESS_SUB_SCENE_CATALOG_H
