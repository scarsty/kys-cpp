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
    void configure(
        const KysChess::ChessBattlefieldDefinition& battlefield,
        KysChess::BiomeThemeOverride theme = KysChess::BiomeThemeOverride::None,
        bool milestone = false);
    void configureSubMap(
        int submapId,
        KysChess::BiomeThemeOverride theme = KysChess::BiomeThemeOverride::None,
        bool milestone = false);
    KysChess::BattleAtmospherePreset preset() const { return profile_.preset; }
    const KysChess::BattleSunLight& sunLight() const { return profile_.sun; }
    void setSunLight(KysChess::BattleSunLight sun) { profile_.sun = sun; }
    float silhouetteOpacity(KysChess::BiomeKitSpriteRef ref) const
    {
        return KysChess::BattleAtmosphere::silhouetteOpacity(ref, profile_);
    }
    bool hasCloudShadows() const { return !cloud_rgba_.empty(); }
    SDL_FColor cloudLight(Pointf world, float opacity) const { return clouds_.sample(cloud_rgba_, world, opacity); }
    Color spriteLight(Pointf world, Color base, bool actor) const
    {
        const float shade = actor && shadow_key_ ? shade_.sample(world) : 0.0f;
        return KysChess::BattleAtmosphere::applySpriteLight(base, cloudLight(world, 1.0f), shade, shadow_tint_);
    }
    void invalidateShadows()
    {
        shadow_key_.reset();
        cast_shadows_.clear();
    }

    // Returns true when the cached geometry is rebuilt.
    bool updateCastShadows(
        const KysChess::BiomeKitScenePlan* plan,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::span<const std::int16_t> buildingHeights = {},
        int heightPixelScale = 0,
        KysChess::BattleShadowLayout layout = KysChess::BattleShadowLayout::ClassicIsometric)
    {
        if (!plan)
        {
            invalidateShadows();
            return false;
        }
        const auto ray = sunLight().gridShadow(96.0f);
        const ShadowKey key{ plan, cameraCell.x, cameraCell.y, viewWidthRegion, viewSumRegion, layout,
                             { ray.x, ray.y } };
        if (shadow_key_ == key) return false;
        KysChess::BattleAtmosphere::buildCastShadows(*plan, profile_, cameraCell, viewWidthRegion,
            viewSumRegion, cast_shadows_, buildingHeights, heightPixelScale, layout);
        shade_.rebuild(cast_shadows_, profile_);
        shadow_key_ = key;
        return true;
    }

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

    // Only airborne effects belong above sprites and combat lights.
    void drawSceneOverlay(
        Engine* engine,
        int viewW,
        int viewH,
        float worldOriginX,
        float worldOriginY,
        double timeSeconds,
        std::optional<Rect> clipRect = std::nullopt,
        const Camera* camera = nullptr);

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
        std::span<const KysChess::BattlePaperSilhouetteCaster> paperCasters,
        const auto& appendQuads, const auto& drawSilhouettes);
    static TexturePtr createRgbaTexture(
        Engine* engine, int width, int height, const std::vector<std::uint8_t>& rgba, BlendMode blend);

    int battlefield_id_ = -1;
    KysChess::BattleAtmosphereProfile profile_{};
    bool textures_dirty_ = true;
    struct ShadowKey
    {
        const KysChess::BiomeKitScenePlan* plan;
        int x, y, width, sum;
        KysChess::BattleShadowLayout layout;
        std::array<float, 2> sunDirection;
        bool operator==(const ShadowKey&) const = default;
    };
    std::optional<ShadowKey> shadow_key_;
    KysChess::BattleShadeField shade_;
    KysChess::BattleCloudLayer clouds_;
    std::vector<std::uint8_t> cloud_rgba_;
    SDL_Color shadow_tint_{};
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
