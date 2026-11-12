#pragma once

class BattleLogView;
#include "BattleLogViewModel.h"
#include "BattleMap.h"
#include "BattlePlaybackPacing.h"
#include "BattlePostBattleSummary.h"
#include "BattlePresentationEffects.h"
#include "BattleReportCollector.h"
#include "BattleSceneCamera.h"
#include "BattleSceneControls.h"
#include "BattleSceneFrameApplier.h"
#include "BattleSceneMapState.h"
#include "BattleScenePaperCameraTouch.h"
#include "BattleScenePauseControl.h"
#include "BattleSceneRenderMath.h"
#include "BattleSceneUnitStore.h"
#include "Camera.h"
#include "ChessSessionTypes.h"
#include "PaperSky.h"
#include "Random.h"
#include "UiFlow.h"
#include "battle/BattleCore.h"
#include "battle/BattleMovement.h"
#include "battle/BattlePresentation.h"
#include "battle/BattleRuntimeSession.h"
#include <array>
#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace KysChess
{
class ChessGameSession;
}

class PositionSwapNode;

class BattleLogView;

class BattleSceneHades : public UiScreen<int>
{
    friend class PositionSwapNode;

public:
    explicit BattleSceneHades(KysChess::ChessGameSession& session);
    ~BattleSceneHades() override;

    UiBackground backgroundPolicy() const override { return UiBackground::None; }
    void setID(int id);
    [[nodiscard]] UiTask<int> run(UiFlow& ui);
    bool onEvent(EngineEvent& event) override;

    void onInputStateTick() override
    {
        updateCameraControls();
    }

    //继承自基类的函数
    virtual void draw() override;
    void drawBackground() override;

    virtual PointerResult onPointerEvent(const PointerEvent& event) override;
    virtual void onTouchSample(const TouchSample& sample) override;
    virtual void onPointerInputReset() override;
    virtual TouchPolicy touchPolicy() const override;

    virtual uint64_t controlLayoutRevision() const override { return battle_control_layout_revision_; }

    virtual bool onContextMenu() override;

    virtual bool onCancel() override;

    const BattleReport& getBattleReport() const { return battle_report_.report(); }

    bool completedSceneRun() const { return completed_scene_run_; }

    const std::optional<KysChess::ChessActionResult>& completedActionResult() const
    {
        return completed_action_result_;
    }

    BattlePostBattleSummary makePostBattleSummary() const;
    static int getOperationType(int attackAreaType);
    static const char* getOperationTypeName(int operationType);

protected:
    static constexpr int TILE_W = 36;
    static constexpr int TILE_H = 18;
    static constexpr int COORD_COUNT = BATTLEMAP_COORD_COUNT;
    RandomDouble rand_;
    int result_ = -1;
    int battle_id_{ };
    int previous_music_{ };
    int render_center_x_{ }, render_center_y_{ };
    int view_width_region_{ }, view_sum_region_{ };
    int man_x_{ }, man_y_{ };
    Point cellAtPoint(SDL_FPoint point) const;
    void renderExtraRoleInfo(
        const KysChess::Battle::BattleRuntimeUnit& unit,
        double x,
        double statusBarY);
    void updateFrameApplierContext();
    [[nodiscard]] UiTask<void> advanceBattleSimulation(UiFlow& ui);
    void ageHurtFlashTimers();
    void advanceScenePresentationFrame();
    [[nodiscard]] UiTask<void> activateBattleControl(UiFlow ui, BattleControlId control);
    UiTask<void> playback(UiFlow ui);
    UiTask<void> refreshLog(UiFlow ui, BattleLogView& log);
    void drawBattleControls();
    void drawPieceInspector();
    BattleControlLayout battleControlLayout() const;
    int pieceAtPoint(SDL_FPoint point) const;
    void selectPieceAtPoint(SDL_FPoint point);
    void dismissPieceInspector();
    bool canToggleBattlePause() const;
    void toggleBattlePause();
    void setBattlePaused(bool paused);
    void updateCameraControls();
    BattleLogViewModel makeInBattleLogModel() const;
    [[nodiscard]] UiTask<void> confirmBattleSurrender(UiFlow& ui);
    void applyBattleAdvance(KysChess::ChessAutomaticAdvanceResult advance);
    void cycleBattleSpeed();
    void togglePaperBattleView();
    void toggleCameraMode();

    void initializeSceneRuntime(const KysChess::Battle::BattleRuntimeSession& runtime);
    void initializeScenePresentationUnits(const std::vector<int>& unitIds);
    void initializeFormationPreviewRuntime();
    void initializeSessionBattleRuntime();
    [[nodiscard]] UiTask<void> runPreBattlePositionSwapIfEnabled(UiFlow& ui);
    [[nodiscard]] UiTask<void> runPositionSwapLoop(UiFlow& ui);
    [[nodiscard]] UiTask<void> runListBasedSwap(UiFlow& ui);
    const KysChess::Battle::BattleRuntimeSession* activeRuntimeSession() const;
    bool isManualCameraEnabled() const;
    std::optional<float> defaultPaperCameraAngleFromRuntimeUnits() const;
    std::optional<Pointf> defaultPaperCameraCenterFromRuntimeUnits() const;
    void updatePaperCameraAutoCenter(bool snap);
    void switchBattleViewMode(bool paperView);
    int getPlaybackUpdatesThisRender();
    [[nodiscard]] UiTask<void> advanceBattlePlayback(UiFlow& ui);
    [[nodiscard]] UiTask<void> advanceBattleStep(UiFlow& ui);
    BattleSceneCameraBounds makeCameraBounds() const;
    Pointf clampPaperCameraCenter(Pointf center) const;
    Pointf clampCameraCenterForActiveView(Pointf center) const;
    Color calculateHurtFlashColor(int unitId, const Color& baseColor) const;
    void drawClassicView();
    void drawPaperView();

    bool use_whole_scene_ = false;
    BattleReportCollector battle_report_;
    KysChess::ChessGameSession* session_transition_source_ = nullptr;
    std::optional<KysChess::ChessActionResult> completed_action_result_;
    int swapSelectedUnitId_ = -1;
    std::optional<Point> swapHoverCell_;
    std::optional<KysChess::Battle::BattleRuntimeSession> formation_preview_runtime_;
    std::unordered_map<int, int> hurt_flash_timers_;
    BattleSceneUnitStore scene_units_;
    std::deque<BattleAttackEffect> attack_effects_;
    std::deque<BattleRoleEchoEffect> role_echo_effects_;
    std::deque<BattleTextEffect> text_effects_;
    BattleAreaEffectSnapshot area_effects_;
    BattleSceneMapState battle_map_;
    Pointf pos_;
    BattlePlaybackPacing playback_pacing_;
    int camera_shake_updates_remaining_{ };
    bool completed_scene_run_{ };
    bool half_speed_step_on_next_render_ = true;
    bool battle_paused_ = false;
    bool active_paper_battle_view_ = false;
    bool camera_auto_center_{ };
    BattleSceneCamera camera_;
    BattleSceneCameraBounds frame_applier_camera_bounds_{ };
    bool manual_camera_enabled_{ };
    BattleSceneFrameApplier frame_applier_;
    Camera paper_camera_;
    PaperSky paper_sky_;
    float paper_camera_angle_ = -2.53f;
    float paper_camera_distance_ = battleScenePaperCameraDefaults().distance;
    float paper_camera_height_ = battleScenePaperCameraDefaults().height;
    BattleControlCapture battle_control_capture_;
    BattleScenePaperCameraTouch paper_camera_touch_;
    uint64_t battle_control_layout_revision_{ };

    struct PieceHitTarget
    {
        int unitId{ };
        SDL_FRect frame{ };
    };

    std::vector<PieceHitTarget> piece_hit_targets_;
    int inspected_unit_id_ = -1;
    bool inspector_pinned_{ };
    BattleInspectorLayout inspector_layout_{ };
    std::optional<PointerIdentity> piece_pointer_;
    SDL_FPoint piece_press_position_{ };
    int pressed_unit_id_ = -1;
};
