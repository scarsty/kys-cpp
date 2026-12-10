#pragma once

class BattleLogView;
#include "BattleLogViewModel.h"
#include "BattleAirTearing.h"
#include "BattleAtmosphereRenderer.h"
#include "BattleGroundSlam.h"
#include "BattleStatusVfx.h"
#include "BattleFogOfWar.h"
#include "BattleMap.h"
#include "BattlePlaybackPacing.h"
#include "BattlePostBattleSummary.h"
#include "BattlePresentationEffects.h"
#include "BattleReportCollector.h"
#include "BattleSceneCamera.h"
#include "BattleSceneControls.h"
#include "BattleSceneFrameApplier.h"
#include "BattleSceneInspector.h"
#include "BattleSceneMapState.h"
#include "BattleScenePaperCameraTouch.h"
#include "BattleScenePauseControl.h"
#include "BattleSceneUnitStore.h"
#include "BattleVfxRenderer.h"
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
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace KysChess
{
class ChessGameSession;
}

class PositionSwapNode;

class BattleLogView;

class BattleSceneHades final : public UiScreen<int>
{
    friend class PositionSwapNode;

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
    int man_x_{ }, man_y_{ };
    void collectRoleStatusBars(
        const KysChess::Battle::BattleRuntimeUnit& unit,
        double x,
        double statusBarY);
    void updateFrameApplierContext();
    [[nodiscard]] UiTask<void> advanceBattleSimulation(UiFlow& ui);
    void ageHurtFlashTimers();
    void advanceScenePresentationFrame();
    [[nodiscard]] UiTask<void> activateBattleControl(UiFlow ui, BattleControlId control, UiPoint press, UiPoint release);
    UiTask<void> playback(UiFlow ui);
    UiTask<void> refreshLog(UiFlow ui, BattleLogView& log);
    void drawBattleControls();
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
    [[nodiscard]] UiTask<void> runPreBattlePositionSwapIfEnabled(UiFlow& ui);
    [[nodiscard]] UiTask<void> runMapBasedSwap(UiFlow& ui, std::span<const int> allies);
    [[nodiscard]] UiTask<void> runListBasedSwap(UiFlow& ui, std::span<const int> allies);
    void swapFormationPositions(int firstUnitId, int secondUnitId);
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
    void drawClassicView(std::pmr::memory_resource* frameMemory);
    void updateClassicBuildings();
    void drawPaperView(std::pmr::memory_resource* frameMemory);
    void resetFogOfWar();
    void updateFogOfWar();
    bool fogOfWarActive() const;
    bool visibleInFog(Pointf position) const;
    bool unitVisibleInFog(int unitId) const;
    bool effectVisibleInFog(const BattleAttackEffect& effect, Pointf position) const;
    void drawClassicFog(const Rect& source, const Rect& destination);
    void updatePaperBuildings(Point cameraCell);
    TextureWarpper* getPaperWallTexture(int tile);
    void drawPaperGround(const Camera& camera, Texture* texture);
    void drawPaperGroundAnimations(const Camera& camera, double timeSeconds);
    void renderPaperGroundMesh(const Camera& camera, Texture* texture);
    void drawPaperFog(const Camera& camera);
    void bindPaperMeshTexture(Texture* texture);
    void flushPaperMeshBatch();
    bool renderPaperProjectedPlane(const Camera& camera, Texture* texture, std::span<const Pointf> world,
        std::span<const FPoint> source, int columns, int rows, Color color,
        const BattleFogOfWar* lighting = nullptr, bool capturePlaneForOverlay = false);
    void drawWugongEffects(const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
        const std::function<std::optional<Pointf>(Pointf)>& projectPoint,
        std::pmr::memory_resource* frameMemory) const;
    void drawGroundSlams(const std::function<std::optional<Pointf>(Pointf)>& project,
        std::pmr::memory_resource* frameMemory) const;

    struct ClassicDrawInfo
    {
        int unitId = -1;
        TextureWarpper* tex{};
        Pointf p;
        Color color{255, 255, 255, 255};
        std::uint8_t alpha = 255;
        float scale = 1.0f;
        int rot{};
        int shadow{};
        std::uint8_t white{};
        bool corpse{};
        bool emissive{};
        std::optional<int> animationPhase;
        bool castsSilhouette{};
    };
    struct PaperSprite
    {
        int unitId = -1;
        Texture* texture{};
        TextureWarpper* tex{};
        float spriteScale = 1.0f;
        Pointf anchor;
        Pointf sortAnchor;
        float sortDepth{};
        std::array<Pointf, 4> world{};
        std::array<FPoint, 4> source{};
        bool hasQuad{};
        Color color{255, 255, 255, 255};
        std::uint8_t alpha = 255;
        int rot{};
        int turn = 1;
        bool subdivideVertical{};
        bool faceCamera{};
        bool usePerspectiveMesh{};
        bool debugRoleTexture{};
        std::uint8_t white{};
        int debugHeadId = -1;
        std::optional<int> animationPhase;
        bool castsSilhouette{};
    };
    std::vector<ClassicDrawInfo> classic_buildings_;
    std::vector<ClassicDrawInfo> classic_draw_infos_;
    std::optional<Point> classic_building_center_;
    std::unordered_map<int, TextureWarpper*> paper_wall_texture_cache_;
    bool paper_wall_edge_ready_{};
    bool paper_cave_wall_edge_ready_{};
    std::optional<Point> paper_building_center_;
    std::vector<PaperSprite> paper_static_sprites_;
    std::vector<PaperSprite> paper_sprites_;
    std::vector<FPoint> paper_plane_destination_, paper_plane_source_;
    std::vector<Pointf> paper_plane_world_;
    std::vector<int> paper_plane_indices_;
    std::array<int, 2> paper_plane_grid_size_{};
    struct PaperMeshBatch
    {
        Texture* texture{};
        float invTexW{};
        float invTexH{};
        std::vector<SDL_Vertex> vertices;
        std::vector<int> indices;
    } paper_mesh_batch_;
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
    BattleFogOfWar fog_;
    BattleLightingRenderer battle_lighting_renderer_;
    BattleAtmosphereRenderer battle_atmosphere_;
    std::vector<KysChess::BattleSilhouetteCaster> classic_shadow_casters_;
    std::vector<KysChess::BattlePaperSilhouetteCaster> paper_shadow_casters_;
    std::vector<Pointf> classic_ground_light_world_;
    std::vector<FPoint> classic_ground_light_screen_, classic_ground_light_uv_;
    std::vector<int> classic_ground_light_indices_;
    std::array<int, 2> classic_ground_light_grid_size_{};
    std::vector<Pointf> fog_allies_;
    std::vector<BattleFogLight> battle_lights_;
    std::vector<Color> fog_shades_;
    BattleAirTearing air_tearing_;
    BattleAirTearingMesh air_tearing_mesh_;
    BattleGroundSlam ground_slams_;
    BattleStatusVfx status_vfx_;
    std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)> fog_texture_{nullptr, SDL_DestroyTexture};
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
    BattleSceneCameraBounds frame_applier_camera_bounds_{ };
    bool manual_camera_enabled_{ };
    BattleSceneFrameApplier frame_applier_;
    PaperSky paper_sky_;
    struct PaperGroundGrid
    {
        int stride{};
        float horizonFadeStart{};
        float horizonFadeEnd{};
        std::vector<Pointf> positions;
        std::vector<FPoint> uv;
        std::vector<float> alpha;
    } paper_ground_grid_;
    std::optional<Camera> paper_ground_projection_;
    std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)> paper_ground_layer_{nullptr, SDL_DestroyTexture};
    bool paper_ground_layer_ready_{};
    std::vector<Pointf> paper_fog_grid_;
    std::vector<FPoint> paper_mesh_destination_, paper_mesh_uv_;
    std::vector<int> paper_mesh_indices_;
    std::vector<Pointf> paper_fog_visible_vertices_;
    float paper_camera_angle_ = -2.53f;
    float paper_camera_distance_ = battleScenePaperCameraDefaults().distance;
    float paper_camera_height_ = battleScenePaperCameraDefaults().height;
    BattleControlCapture battle_control_capture_;
    UiPoint battle_control_press_position_{};
    BattleScenePaperCameraTouch paper_camera_touch_;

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
