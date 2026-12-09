#pragma once

#include "BattleAtmosphere.h"
#include "Engine.h"

#include <memory>
#include <vector>

class BattleAtmosphereRenderer
{
public:
    void configure(int battlefieldId);
    void invalidateShadows();
    void updateCastShadows(
        const KysChess::BiomeKitScenePlan* plan,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion);

    void drawGroundShadows(Engine* engine, const Rect& baseRect0, const Rect& rect1, int viewW, int viewH);
    void drawSceneOverlay(
        Engine* engine,
        int viewW,
        int viewH,
        float worldOriginX,
        float worldOriginY,
        float timeSeconds);

private:
    using TexturePtr = std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)>;

    void ensureResources(Engine* engine);
    static TexturePtr createRgbaTexture(
        Engine* engine, int width, int height, const std::vector<std::uint8_t>& rgba, BlendMode blend);

    int battlefield_id_ = -1;
    KysChess::BattleAtmosphereProfile profile_{};
    bool textures_dirty_ = true;
    std::optional<Point> shadow_center_;
    int shadow_width_region_ = -1;
    int shadow_sum_region_ = -1;
    std::vector<KysChess::BattleCastShadow> cast_shadows_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;

    TexturePtr soft_shadow_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr cloud_shadow_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr sun_shaft_tex_{ nullptr, SDL_DestroyTexture };
    TexturePtr weather_atlas_tex_{ nullptr, SDL_DestroyTexture };
};
