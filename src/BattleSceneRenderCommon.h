#ifndef KYS_SRC_BATTLE_SCENE_RENDER_COMMON_H
#define KYS_SRC_BATTLE_SCENE_RENDER_COMMON_H

#include "BattleAirTearing.h"
#include "BattleFogOfWar.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneMapState.h"
#include "BattleSceneUnitStore.h"
#include "BattleStatusVfx.h"
#include "BattleWugongVfx.h"
#include "Engine.h"
#include "Point.h"
#include "TextureManager.h"
#include "Types.h"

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

namespace ScenePreloader { class LoadQueue; }

struct BattleFloatingTextDraw
{
    const BattleTextEffect* effect{};
    UiPoint anchor;
    int size{};
};

struct BattleRoleEchoRenderState
{
    const KysChess::Battle::BattleRuntimeUnit* source = nullptr;
    Pointf position;
    Pointf facing;
};

struct BattlePreparedActorSprite
{
    const KysChess::Battle::BattleRuntimeUnit* unit{};
    TextureWarpper* tex{};
    Pointf position;
    Pointf sortPosition;
    Color color{255, 255, 255, 255};
    std::uint8_t white{};
    int faceTowards{};
    float roleInfoAnchorZ{};
    bool castsShadow{};
};

class BattleSceneRenderCommon
{
public:
    void resetFogOfWar(BattleSceneMapState& map, int coordCount, int tileW);
    void updateFogOfWar(
        const BattleSceneUnitStore& units,
        const std::deque<BattleAttackEffect>& attackEffects,
        const BattleGroundSlam& groundSlams,
        const BattleAreaEffectSnapshot& areaEffects,
        bool isFormationPreview);

    bool fogOfWarActive() const;
    bool visibleInFog(Pointf position, bool isFormationPreview) const;
    bool unitVisibleInFog(const BattleSceneUnitStore& units, int unitId, bool isFormationPreview) const;
    bool effectVisibleInFog(
        const BattleSceneUnitStore& units,
        const BattleAttackEffect& effect,
        Pointf position,
        bool isFormationPreview) const;

    const BattleFogOfWar& fog() const { return fog_; }
    Texture* fogTexture() const { return fog_texture_.get(); }

    void prepareActorSprites(
        std::pmr::vector<BattlePreparedActorSprite>& out,
        const BattleSceneUnitStore& units,
        const std::unordered_map<int, int>& hurtFlashTimers,
        bool isFormationPreview,
        bool battleEnded,
        std::optional<Pointf> paperViewDir = std::nullopt,
        std::optional<Pointf> paperRight = std::nullopt) const;

    void drawGroundSlams(
        const BattleSceneUnitStore& units,
        const std::deque<BattleAttackEffect>& attackEffects,
        const BattleGroundSlam& groundSlams,
        bool isFormationPreview,
        const std::function<std::optional<Pointf>(Pointf)>& project,
        std::pmr::memory_resource* frameMemory) const;

    void drawWugongEffects(
        const BattleSceneUnitStore& units,
        const BattleStatusVfx& statusVfx,
        const std::deque<BattleAttackEffect>& attackEffects,
        bool isFormationPreview,
        const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
        const std::function<std::optional<Pointf>(Pointf)>& projectPoint,
        std::pmr::memory_resource* frameMemory) const;

    static void renderRefractedBattleScene(
        std::span<const BattleAirTearingRing> rings,
        BattleAirTearingMesh& mesh,
        std::pmr::memory_resource* frameMemory,
        std::optional<Rect> sceneSource = std::nullopt);

    static void queueFloatingTextGlyphs(ScenePreloader::LoadQueue& loads, const std::string& skillNames);
    static void drawBattleFloatingTexts(std::span<BattleFloatingTextDraw> labels);

    static std::optional<BattleRoleEchoRenderState> roleEchoRenderState(
        const BattleSceneUnitStore& units,
        const BattleRoleEchoEffect& effect);

    static TextureWarpper* fightGroupTexture(TextureGroup* group, int index);
    static std::array<int, 5> readBattleFightFramesForGroup(TextureGroup* group);
    static double renderGroundY(const Pointf& position);
    static Color calculateHurtFlashColor(
        const std::unordered_map<int, int>& hurtFlashTimers,
        int unitId,
        const Color& baseColor);
    static int realTowardsToPaperFaceTowards(
        const Pointf& dir,
        const Pointf& viewDir,
        const Pointf& paperRight,
        int currentFaceTowards);

private:
    BattleFogOfWar fog_;
    std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)> fog_texture_{nullptr, SDL_DestroyTexture};
    std::vector<Pointf> fog_allies_;
    std::vector<BattleFogLight> battle_lights_;
    std::vector<Color> fog_shades_;
};

#endif // KYS_SRC_BATTLE_SCENE_RENDER_COMMON_H
