#ifndef KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H
#define KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H

#include "BattleAtmosphere.h"
#include "Camera.h"
#include "CaveArt.h"
#include "Engine.h"
#include "TextureManager.h"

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
    KysChess::CaveStyle caveStyle() const { return profile_.caveStyle; }
    Color caveRockLight(Color base) const
    {
        return KysChess::BattleAtmosphere::caveRockLight(base, caveStyle());
    }
    struct CaveWallLight
    {
        Texture* texture{};
        Rect source{};
        Texture* ornament{};
        Rect crop{};
        Point mount{};
        int edge{};
        float ornamentSize{};
        bool inset{};
    };
    CaveWallLight caveWallLight(int x, int y, const KysChess::BiomeKitCellLayers& wall, TextureWarpper* ornament);
    const KysChess::BattleSunLight& sunLight() const { return profile_.sun; }
    void setSunLight(KysChess::BattleSunLight sun) { profile_.sun = sun; }
    static bool selfLit(KysChess::BiomeKitSpriteRef ref)
    {
        return KysChess::BattleAtmosphere::fixtureLight(ref) != KysChess::StageLight::None;
    }
    float silhouetteOpacity(KysChess::BiomeKitSpriteRef ref) const
    {
        return KysChess::BattleAtmosphere::silhouetteOpacity(ref, profile_);
    }
    Color spriteLight(Pointf world, Color base, bool actor) const
    {
        const float shade = actor && shadow_key_ ? shade_.sample(world) : 0.0f;
        // Keep team colors legible in deep shade. Scenery still receives the full ambient tint.
        const bool dim = profile_.indoorFill.has_value() || profile_.preset == KysChess::BattleAtmospherePreset::StarTerrace
            || profile_.preset == KysChess::BattleAtmospherePreset::SanctumGorge;
        const auto light = ambient_.sample(ambient_rgba_, world, actor ? (dim ? .42f : .76f) : 1.f);
        return KysChess::BattleAtmosphere::applySpriteLight(base, light, shade, shadow_tint_);
    }
    void invalidateShadows()
    {
        shadow_key_.reset();
        cast_shadows_.clear();
        ambient_rgba_.clear();
    }

    // Returns true when the cached geometry is rebuilt.
    bool updateCastShadows(
        const KysChess::BiomeKitScenePlan& plan,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::span<const std::int16_t> buildingHeights = {},
        int heightPixelScale = 0,
        KysChess::BattleShadowLayout layout = KysChess::BattleShadowLayout::ClassicIsometric)
    {
        const auto ray = sunLight().gridShadow(96.0f);
        const ShadowKey key{ &plan, cameraCell.x, cameraCell.y, viewWidthRegion, viewSumRegion, layout,
                             { ray.x, ray.y } };
        if (shadow_key_ == key) return false;
        if (shadow_key_ && shadow_key_->plan != &plan) ambient_rgba_.clear();
        KysChess::BattleAtmosphere::buildCastShadows(plan, profile_, cameraCell, viewWidthRegion,
            viewSumRegion, cast_shadows_, buildingHeights, heightPixelScale, layout);
        shade_.rebuild(cast_shadows_, profile_);
        shadow_key_ = key;
        return true;
    }

    // Draws non-stacking multiplicative ground shadows (walls + real sprite silhouettes),
    // canopy light and fixture pools before fog of war.
    void drawClassicGroundLighting(
        Engine* engine,
        const Rect& baseRect0,
        const Rect& rect1,
        int viewW,
        int viewH,
        double timeSeconds,
        std::span<const KysChess::BattleSilhouetteCaster> silhouetteCasters = {});

    struct GroundReceiver { FPoint screen; Pointf world; float opacity; };
    void drawPaperGroundLighting(
        Engine* engine,
        const Camera& camera,
        int viewW,
        int viewH,
        double timeSeconds,
        std::span<const GroundReceiver> receivers,
        std::span<const int> groundIndices,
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
        int viewW,
        int viewH,
        double timeSeconds,
        Pointf viewRight,
        bool hasSilhouettes,
        std::span<const KysChess::BattlePaperSilhouetteCaster> paperCasters,
        const auto& appendQuads, const auto& drawSilhouettes, const auto& drawAmbient);
    static TexturePtr createRgbaTexture(
        Engine* engine, int width, int height, const std::vector<std::uint8_t>& rgba, BlendMode blend);

    KysChess::BattleAtmosphereProfile profile_{};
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
    KysChess::BattleAmbientLayer ambient_;
    std::vector<std::uint8_t> ambient_rgba_;
    SDL_Color shadow_tint_{};
    std::vector<KysChess::BattleCastShadow> cast_shadows_;
    std::vector<KysChess::BattleGroundQuad> ground_quads_;
    std::vector<KysChess::BattleGroundQuad> stage_shafts_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;

    TexturePtr soft_shadow_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr shadow_buffer_tex_{ nullptr, SDL_DestroyTexture };
    int shadow_buf_w_ = 0;
    int shadow_buf_h_ = 0;
    bool shadow_buffer_checked_ = false;
    bool shadow_buffer_supported_ = false;
    bool shadow_buffer_active_ = false;
    TexturePtr ambient_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr sun_shaft_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr weather_atlas_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr cave_atlas_{ nullptr, SDL_DestroyTexture };
};

#endif // KYS_SRC_BATTLE_ATMOSPHERE_RENDERER_H
