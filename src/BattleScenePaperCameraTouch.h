#ifndef KYS_SRC_BATTLE_SCENE_PAPER_CAMERA_TOUCH_H
#define KYS_SRC_BATTLE_SCENE_PAPER_CAMERA_TOUCH_H

#include "BattleSceneControls.h"

#include <map>
#include <optional>
#include <vector>

enum class PaperCameraTouchActionType
{
    ControlActivated,
    PanActivated,
    Pan,
    Pair,
    Tap
};

struct PaperCameraTouchAction
{
    PaperCameraTouchActionType type{ };
    BattleControlId control = BattleControlId::None;
    UiPoint delta{ };
    float previousSpan{ };
    float currentSpan{ };
    UiPoint pressPosition{};
};

class BattleScenePaperCameraTouch
{
public:
    std::vector<PaperCameraTouchAction> process(const TouchSample& sample, const BattleControlLayout& controls);
    void reset();

    std::size_t activeContactCount() const { return contacts_.size(); }

private:
    enum class Ownership
    {
        Ignored,
        Control,
        Camera
    };

    struct Contact
    {
        Ownership ownership{ };
        UiPoint position{ };
        BattleControlId control = BattleControlId::None;
        bool tapEligible = true;
        UiPoint downPosition{ };
    };

    struct PairGeometry
    {
        UiPoint centroid{ };
        float span{ };
    };

    std::vector<TouchFingerKey> cameraKeys() const;
    PairGeometry pairGeometry(const std::vector<TouchFingerKey>& keys) const;
    void rebaselineCamera();
    void handleDown(const TouchSample& sample, const BattleControlLayout& controls);
    std::vector<PaperCameraTouchAction> handleMotion(const TouchSample& sample);
    std::vector<PaperCameraTouchAction> handleUp(const TouchSample& sample, const BattleControlLayout& controls);
    void handleContactCanceled(const TouchSample& sample);

    std::map<TouchFingerKey, Contact> contacts_;
    std::optional<TouchFingerKey> armedControlKey_;
    BattleControlId armedControl_ = BattleControlId::None;
    int controlContactCount_{ };
    UiPoint singleBaseline_{ };
    UiPoint singlePrevious_{ };
    bool singlePanActive_{ };
    PairGeometry pairPrevious_{ };
    bool pairBaselineValid_{ };
};

#endif // KYS_SRC_BATTLE_SCENE_PAPER_CAMERA_TOUCH_H
