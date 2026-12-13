#ifndef KYS_SRC_BATTLE_SCENE_PAPER_RENDERER_H
#define KYS_SRC_BATTLE_SCENE_PAPER_RENDERER_H

#include "BattleAirTearing.h"
#include "BattleAtmosphereRenderer.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneControls.h"
#include "BattleSceneInspector.h"
#include "BattleSceneMapState.h"
#include "BattleSceneRenderMath.h"
#include "BattleScenePaperCameraTouch.h"
#include "BattleScenePauseControl.h"
#include "BattleSceneRenderCommon.h"
#include "BattleSceneUnitStore.h"
#include "BattleStatusVfx.h"
#include "BattleVfxRenderer.h"
#include "Camera.h"
#include "Engine.h"
#include "PaperCameraControlMath.h"
#include "PaperSky.h"
#include "Point.h"
#include "Types.h"
#include "battle/BattleRuntimeSession.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

class BattleScenePaperRenderer
{
public:
    struct Context
    {
        const BattleSceneRenderCommon& common;
        BattleSceneMapState& battleMap;
        const BattleSceneUnitStore& sceneUnits;
        BattleLightingRenderer& lightingRenderer;
        BattleAtmosphereRenderer& atmosphere;
        const BattleAreaEffectSnapshot& areaEffects;
        const BattleGroundSlam& groundSlams;
        const BattleAirTearing& airTearing;
        BattleAirTearingMesh& airTearingMesh;
        const BattleStatusVfx& statusVfx;
        const std::deque<BattleAttackEffect>& attackEffects;
        const std::deque<BattleRoleEchoEffect>& roleEchoEffects;
        const std::deque<BattleTextEffect>& textEffects;
        const std::unordered_map<int, int>& hurtFlashTimers;
        const KysChess::Battle::BattleRuntimeSession* activeRuntimeSession{};
        Pointf& cameraPos;
        int jitterX{};
        int jitterY{};
        int renderCenterX{};
        int renderCenterY{};
        int viewWidthRegion{};
        int viewSumRegion{};
        int cameraShakeUpdatesRemaining{};
        bool cameraAutoCenter{};
        bool battlePaused{};
        bool isFormationPreview{};
        bool battleEnded{};
        std::vector<BattleScenePieceHitTarget>& pieceHitTargets;
        std::vector<Engine::SquareTextureDraw>& statusBarDraws;
    };

    struct TouchCallbacks
    {
        std::function<void(UiPoint)> onTap;
        std::function<void(BattleControlId, UiPoint, UiPoint)> onControlActivated;
    };

    void resetSky();
    void invalidateGroundCache();
    void resetTouch();
    void onViewActivated();

    static Pointf clampCameraCenter(Pointf center);
    void updateAutoCenter(Pointf& cameraPos, const BattleSceneUnitStore& units, bool snap) const;
    void handleKeyboardControls(Pointf& cameraPos, bool& cameraAutoCenter);
    void handleOrbitDrag(float deltaX, float deltaY, int uiW, int uiH);
    void handleMouseWheel(float wheelY);
    void handleTouchSample(
        const TouchSample& sample,
        const BattleControlLayout& controls,
        int uiW,
        int uiH,
        Pointf& cameraPos,
        bool& cameraAutoCenter,
        const TouchCallbacks& callbacks);

    void draw(const Context& ctx, std::pmr::memory_resource* frameMemory);

private:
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
        bool caveRock{};
        struct WallLight
        {
            std::size_t support;
            Point mount;
            bool ornament{};
        };
        std::optional<WallLight> wallLight;
        BattleSceneRenderMath::CaveCurve curve;
        bool receivesLocalLight() const { return !wallLight && (!caveRock || curve.side); }
        Color color{255, 255, 255, 255};
        std::uint8_t alpha = 255;
        int rot{};
        int turn = 1;
        bool faceCamera{};
        bool usePerspectiveMesh{};
        bool isRoleSprite{};
        bool selfLit{};
        std::uint8_t white{};
        std::optional<int> animationPhase;
        float silhouetteOpacity{};
    };

    struct PaperMeshBatch
    {
        Texture* texture{};
        float invTexW{};
        float invTexH{};
        std::vector<SDL_Vertex> vertices;
        std::vector<int> indices;
    };

    struct CachedPlane
    {
        int vertexBegin{}, vertexEnd{};
        int indexBegin{}, indexEnd{};
        bool ready{};
    };

    struct PaperGroundGrid
    {
        int stride{};
        float horizonFadeStart{};
        float horizonFadeEnd{};
        std::vector<Pointf> positions;
        std::vector<FPoint> uv;
        std::vector<float> alpha;
        std::vector<BattleAtmosphereRenderer::GroundReceiver> receivers;
        std::vector<int> indices;
    };

    void drawPaperGround(const Context& ctx, const Camera& camera, Texture* texture);
    void drawPaperGroundAnimations(const Context& ctx, const Camera& camera, double timeSeconds);
    void renderPaperGroundMesh(const Camera& camera, Texture* texture);
    void drawPaperFog(const Context& ctx, const Camera& camera);
    void bindPaperMeshTexture(Texture* texture);
    void flushPaperMeshBatch();
    bool renderPaperProjectedPlane(
        BattleLightingRenderer& lightingRenderer,
        const Camera& camera,
        Texture* texture,
        std::span<const Pointf> world,
        std::span<const FPoint> source,
        int columns,
        int rows,
        Color color,
        const BattleFogOfWar* lighting = nullptr,
        bool capturePlaneForOverlay = false,
        const BattleSceneRenderMath::CaveCurve* curve = nullptr);
    void updatePaperBuildings(const Context& ctx, Point cameraCell);

    Uint64 last_control_ticks_{};
    PaperSky paper_sky_;
    PaperGroundGrid paper_ground_grid_;
    std::optional<Camera> paper_ground_projection_;
    std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)> paper_ground_layer_{nullptr, SDL_DestroyTexture};
    bool paper_ground_layer_ready_{};
    std::vector<Pointf> paper_fog_grid_;
    std::vector<float> paper_fog_alpha_;
    int paper_fog_stride_{};
    float paper_fog_horizon_start_{};
    float paper_fog_horizon_end_{};
    std::vector<FPoint> paper_mesh_destination_, paper_mesh_uv_;
    std::vector<int> paper_mesh_indices_;
    std::vector<Pointf> paper_fog_visible_vertices_;
    std::optional<Point> paper_building_center_;
    std::array<int, 3> paper_building_sun_key_{};
    std::vector<PaperSprite> paper_static_sprites_;
    std::vector<PaperSprite> paper_sprites_;
    std::vector<std::size_t> paper_sprite_order_;
    std::optional<Camera> wall_projection_;
    std::vector<CachedPlane> wall_planes_;
    std::vector<SDL_Vertex> wall_vertices_;
    std::vector<int> wall_indices_;
    std::vector<FPoint> paper_plane_destination_, paper_plane_source_;
    std::vector<Pointf> paper_plane_world_;
    std::vector<int> paper_plane_indices_;
    std::array<int, 2> paper_plane_grid_size_{};
    PaperMeshBatch paper_mesh_batch_;
    std::vector<KysChess::BattlePaperSilhouetteCaster> paper_shadow_casters_;
    float paper_camera_angle_ = -2.53f;
    float paper_camera_distance_ = battleScenePaperCameraDefaults().distance;
    float paper_camera_height_ = battleScenePaperCameraDefaults().height;
    BattleScenePaperCameraTouch paper_camera_touch_;
};

#endif // KYS_SRC_BATTLE_SCENE_PAPER_RENDERER_H
