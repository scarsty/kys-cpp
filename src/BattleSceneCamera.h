#ifndef KYS_SRC_BATTLE_SCENE_CAMERA_H
#define KYS_SRC_BATTLE_SCENE_CAMERA_H

#include "BattleSceneUnitStore.h"
#include "PointerInput.h"
#include "Point.h"

#include <optional>

struct BattleSceneCameraBounds
{
    float sceneWidth = 0.0f;
    float sceneHeight = 0.0f;
    float renderCenterX = 0.0f;
    float renderCenterY = 0.0f;
};

class BattleSceneCamera
{
public:
    std::optional<Pointf> handleManualInput(
        const PointerEvent& event,
        const Pointf& center,
        BattleSceneCameraBounds bounds,
        bool enabled);

    bool manualDragging() const { return manualDragging_; }

    void cancelDrag() { manualDragging_ = false; }

    Pointf updateAuto(
        const Pointf& center,
        const BattleSceneUnitStore& units,
        BattleSceneCameraBounds bounds);
    void focusOn(const Pointf& focusPoint, int zoomFrames);
    void reset(Pointf center);
    void decreaseCloseUp();
    static Pointf clampCenter(Pointf center, BattleSceneCameraBounds bounds);

    bool closeUpActive() const;
    int closeUpFrames() const;
    int closeUpTotalFrames() const;

private:
    bool manualDragging_ = false;
    Pointf target_;
    int closeUp_ = 0;
    int closeUpTotal_ = 0;
};

#endif // KYS_SRC_BATTLE_SCENE_CAMERA_H
