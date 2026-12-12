#ifndef KYS_SRC_BATTLE_SCENE_HADES_H
#define KYS_SRC_BATTLE_SCENE_HADES_H

#include "BattleAirTearing.h"
#include "BattleAtmosphereRenderer.h"
#include "BattleGroundSlam.h"
#include "BattleLogViewModel.h"
#include "BattleMap.h"
#include "BattlePlaybackPacing.h"
#include "BattlePostBattleSummary.h"
#include "BattlePresentationEffects.h"
#include "BattleReportCollector.h"
#include "BattleSceneCamera.h"
#include "BattleSceneClassicRenderer.h"
#include "BattleSceneControls.h"
#include "BattleSceneFrameApplier.h"
#include "BattleSceneInspector.h"
#include "BattleSceneMapState.h"
#include "BattleScenePaperRenderer.h"
#include "BattleSceneRenderCommon.h"
#include "BattleSceneUnitStore.h"
#include "BattleStatusVfx.h"
#include "BattleVfxRenderer.h"
#include "ChessSessionTypes.h"
#include "Random.h"
#include "UiFlow.h"
#include "battle/BattleRuntimeSession.h"
#include <cstddef>
#include <deque>
#include <optional>
#include <unordered_map>
#include <vector>

namespace KysChess
{
class ChessGameSession;
}

class BattleLogView;

class BattleSceneHades final : public UiScreen<int>
{
public:
    explicit BattleSceneHades(
        KysChess::ChessGameSession& session, std::optional<int> playbackSpeed = {},
        std::optional<int> pauseAtFrame = {}, bool pauseOnDeath = false);
    ~BattleSceneHades() override;

    [[nodiscard]] UiTask<int> run(UiFlow& ui, std::optional<int> battleMusicId = std::nullopt);

    const BattleReport& getBattleReport() const { return battle_report_.report(); }

    bool completedSceneRun() const { return completed_scene_run_; }

    const std::optional<KysChess::ChessActionResult>& completedActionResult() const
    {
        return completed_action_result_;
    }

    BattlePostBattleSummary makePostBattleSummary() const;

private:
    void setID(int id);
    void draw() override;
    void drawBackground() override;
    void drawTopmostOverlay() override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onTouchSample(const TouchSample& sample) override;
    TouchPolicy touchPolicy() const override;


    static constexpr int TILE_W = 36;
    static constexpr int TILE_H = 18;
    static constexpr int COORD_COUNT = BATTLEMAP_COORD_COUNT;
    RandomDouble rand_;
    int result_ = -1;
    int battle_id_{ };
    int previous_music_{ };
    int render_center_x_{ }, render_center_y_{ };
    int view_width_region_{ }, view_sum_region_{ };
    [[nodiscard]] UiTask<void> advanceBattleSimulation(UiFlow& ui, bool extraPlaybackStep);
    void ageHurtFlashTimers();
    void advanceScenePresentationFrame();
    [[nodiscard]] UiTask<void> activateBattleControl(UiFlow ui, BattleControlId control, UiPoint press, UiPoint release);
    UiTask<void> playback(UiFlow ui);
    UiTask<void> refreshLog(UiFlow ui, BattleLogView& log);
    void drawPieceInspector();
    const KysChess::ChessTermMark* inspectorDurationAt(UiPoint position) const;
    BattleControlLayout battleControlLayout() const;
    void selectPieceAtPoint(UiPoint point);
    void dismissPieceInspector();
    bool canToggleBattlePause() const;
    void toggleBattlePause();
    void setBattlePaused(bool paused);
    void updateCameraControls();
    BattleLogViewModel makeInBattleLogModel() const;
    [[nodiscard]] UiTask<void> confirmBattleSurrender(UiFlow& ui);
    [[nodiscard]] UiTask<void> openBattleLog(UiFlow ui);
    void applyBattleAdvance(KysChess::ChessAutomaticAdvanceResult advance);
    void cycleBattleSpeed();
    void togglePaperBattleView();
    void toggleCameraMode();

    void initializeSceneRuntime(const KysChess::Battle::BattleRuntimeSession& runtime);
    void initializeScenePresentationUnits(const std::vector<int>& unitIds);
    void initializeFormationPreviewRuntime();
    void initializeSessionBattleRuntime();
    const KysChess::Battle::BattleRuntimeSession* activeRuntimeSession() const;
    bool isManualCameraEnabled() const;
    void switchBattleViewMode(bool paperView);
    int getPlaybackUpdatesThisRender();
    [[nodiscard]] UiTask<void> advanceBattlePlayback(UiFlow& ui);
    [[nodiscard]] UiTask<void> advanceBattleStep(UiFlow& ui, bool extraPlaybackStep);
    BattleSceneCameraBounds makeCameraBounds() const;
    Pointf clampCameraCenterForActiveView(Pointf center) const;

    std::vector<std::byte> frame_memory_storage_;
    std::vector<BattleStatusVfxUnit> status_vfx_units_;
    BattleReportCollector battle_report_;
    KysChess::ChessGameSession* session_transition_source_ = nullptr;
    std::optional<KysChess::ChessActionResult> completed_action_result_;
    std::optional<KysChess::Battle::BattleRuntimeSession> formation_preview_runtime_;
    std::unordered_map<int, int> hurt_flash_timers_;
    BattleSceneUnitStore scene_units_;
    std::deque<BattleAttackEffect> attack_effects_;
    std::deque<BattleRoleEchoEffect> role_echo_effects_;
    std::deque<BattleTextEffect> text_effects_;
    BattleAreaEffectSnapshot area_effects_;
    BattleSceneMapState battle_map_;
    BattleSceneRenderCommon render_common_;
    BattleSceneClassicRenderer classic_renderer_;
    BattleScenePaperRenderer paper_renderer_;
    BattleLightingRenderer battle_lighting_renderer_;
    BattleAtmosphereRenderer battle_atmosphere_;
    BattleAirTearing air_tearing_;
    BattleAirTearingMesh air_tearing_mesh_;
    BattleGroundSlam ground_slams_;
    BattleStatusVfx status_vfx_;
    Pointf pos_;
    BattlePlaybackPacing playback_pacing_;
    int camera_shake_updates_remaining_{ };
    bool completed_scene_run_{ };
    bool half_speed_step_on_next_render_ = true;
    std::optional<int> playback_speed_override_;
    std::optional<int> pause_at_frame_;
    bool pause_on_death_{};
    bool battle_paused_ = false;
    bool active_paper_battle_view_ = false;
    bool camera_auto_center_{ };
    BattleSceneCamera camera_;
    BattleSceneFrameApplier frame_applier_;
    BattleControlCapture battle_control_capture_;
    UiPoint battle_control_press_position_{};

    std::vector<BattleScenePieceHitTarget> piece_hit_targets_;
    std::vector<Engine::SquareTextureDraw> status_bar_draws_;
    int inspected_unit_id_ = -1;
    bool inspector_pinned_{ };
    bool inspector_hint_seen_ = false;
    BattleInspectorLayout inspector_layout_{ };
    std::vector<KysChess::ChessTermMark> inspector_durations_;
    std::optional<PointerIdentity> piece_pointer_;
    UiPoint piece_press_position_{ };
    int pressed_unit_id_ = -1;
};

#endif // KYS_SRC_BATTLE_SCENE_HADES_H
