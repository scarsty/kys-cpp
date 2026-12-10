#ifndef KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H
#define KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H

#include "BattleAtmosphere.h"
#include "Camera.h"
#include "Engine.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class BattleAtmosphereRenderer
{
public:
    void configure(const KysChess::ChessBattlefieldDefinition& battlefield);
    void configureSubMap(int submapId);
    void invalidateShadows();
    void updateCastShadows(
        const KysChess::BiomeKitScenePlan* plan,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::span<const std::int16_t> buildingHeights = {},
        int heightPixelScale = 0,
        KysChess::BattleShadowLayout layout = KysChess::BattleShadowLayout::ClassicIsometric);

    // Draws non-stacking multiplicative ground shadows (walls + real sprite silhouettes),
    // cavern torches, and diagonal sunlit bands BEFORE fog of war.
    void drawClassicGroundLighting(
        Engine* engine,
        const KysChess::BiomeKitScenePlan* plan,
        const Rect& baseRect0,
        const Rect& rect1,
        int viewW,
        int viewH,
        double timeSeconds,
        std::span<const KysChess::BattleSilhouetteCaster> silhouetteCasters = {});

    void drawPaperGroundLighting(
        Engine* engine,
        const KysChess::BiomeKitScenePlan* plan,
        const Camera& camera,
        int viewW,
        int viewH,
        double timeSeconds,
        std::span<const KysChess::BattlePaperSilhouetteCaster> silhouetteCasters = {});

    // Returns true when the last ground-lighting pass composited real silhouette shadows via shadow_buffer_tex_.
    bool usesSilhouetteShadows() const { return shadow_buffer_active_; }

    // Draws multiplicative cloud shadows and biome weather particles (optionally clipped to map bounds).
    void drawSceneOverlay(
        Engine* engine,
        int viewW,
        int viewH,
        float worldOriginX,
        float worldOriginY,
        double timeSeconds,
        std::optional<Rect> clipRect = std::nullopt);

private:
    using TexturePtr = std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)>;

    void ensureResources(Engine* engine);
    bool ensureShadowBuffer(SDL_Renderer* renderer, int viewW, int viewH);
    void resolveAndCompositeShadowBuffer(
        SDL_Renderer* renderer,
        SDL_Texture* prevTarget,
        bool prevClipEnabled,
        const SDL_Rect& prevClip,
        SDL_Color shadowTint);
    void drawGroundLightingShared(
        Engine* engine,
        const KysChess::BiomeKitScenePlan* plan,
        int viewW,
        int viewH,
        double timeSeconds,
        bool hasSilhouettes,
        const std::function<void(float zOffset, int subdivisions)>& appendQuads,
        const std::function<void(SDL_BlendMode accumBlend)>& drawSilhouettes);
    static TexturePtr createRgbaTexture(
        Engine* engine, int width, int height, const std::vector<std::uint8_t>& rgba, BlendMode blend);

    int battlefield_id_ = -1;
    KysChess::BattleAtmosphereProfile profile_{};
    bool textures_dirty_ = true;
    std::optional<Point> shadow_center_;
    int shadow_width_region_ = -1;
    int shadow_sum_region_ = -1;
    KysChess::BattleShadowLayout shadow_layout_ = KysChess::BattleShadowLayout::ClassicIsometric;
    std::vector<KysChess::BattleCastShadow> cast_shadows_;
    std::vector<KysChess::BattleGroundQuad> ground_quads_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;

    TexturePtr soft_shadow_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr shadow_buffer_tex_{ nullptr, SDL_DestroyTexture };
    int shadow_buf_w_ = 0;
    int shadow_buf_h_ = 0;
    bool shadow_buffer_checked_ = false;
    bool shadow_buffer_supported_ = false;
    bool shadow_buffer_active_ = false;
    TexturePtr cloud_shadow_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr sun_shaft_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr weather_atlas_tex_{ nullptr, SDL_DestroyTexture };
};

#endif // KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H
