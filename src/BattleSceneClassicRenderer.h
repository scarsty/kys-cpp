#ifndef KYS_SRC_BATTLE_SCENE_CLASSIC_RENDERER_H
#define KYS_SRC_BATTLE_SCENE_CLASSIC_RENDERER_H

#include "BattleAirTearing.h"
#include "BattleAtmosphereRenderer.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneInspector.h"
#include "BattleSceneMapState.h"
#include "BattleSceneRenderMath.h"
#include "BattleSceneRenderCommon.h"
#include "BattleSceneUnitStore.h"
#include "BattleStatusVfx.h"
#include "BattleVfxRenderer.h"
#include "Engine.h"
#include "Point.h"
#include "Types.h"
#include "battle/BattleRuntimeSession.h"

#include <array>
#include <cstdint>
#include <deque>
#include <memory_resource>
#include <optional>
#include <unordered_map>
#include <vector>

class BattleSceneClassicRenderer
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
        Pointf cameraPos;
        int jitterX{};
        int jitterY{};
        int renderCenterX{};
        int renderCenterY{};
        int viewWidthRegion{};
        int viewSumRegion{};
        bool closeUpActive{};
        bool isFormationPreview{};
        bool battleEnded{};
        std::vector<BattleScenePieceHitTarget>& pieceHitTargets;
        std::vector<Engine::SquareTextureDraw>& statusBarDraws;
    };

    void invalidateBuildings();
    void draw(const Context& ctx, std::pmr::memory_resource* frameMemory);

private:
    struct ClassicDrawInfo
    {
        size_t insertionOrder{};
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
        bool selfLit{};
        std::optional<int> animationPhase;
        float silhouetteOpacity{};
        BattleSceneRenderMath::CaveCurve curve;
        int caveMask = -1;
        TextureWarpper* basalt{};
        Point caveCell{};
        BattleAtmosphereRenderer::CaveWallLight wallLight;
    };

    void updateClassicBuildings(const Context& ctx, Point cameraCell);
    void drawClassicFog(const Context& ctx, const Rect& source, const Rect& destination);

    std::vector<SDL_Vertex> ground_vertices_;
    std::vector<int> ground_indices_;
    std::vector<ClassicDrawInfo> classic_buildings_;
    std::vector<ClassicDrawInfo> classic_draw_infos_;
    std::optional<Point> classic_building_center_;
    std::vector<KysChess::BattleSilhouetteCaster> classic_shadow_casters_;
    std::vector<Pointf> classic_ground_light_world_;
    std::vector<FPoint> classic_ground_light_screen_, classic_ground_light_uv_;
    std::vector<int> classic_ground_light_indices_;
    std::array<int, 2> classic_ground_light_grid_size_{};
};

#endif // KYS_SRC_BATTLE_SCENE_CLASSIC_RENDERER_H
