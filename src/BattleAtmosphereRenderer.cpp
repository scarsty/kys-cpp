#include "BattleAtmosphereRenderer.h"

void BattleAtmosphereRenderer::configure(int battlefieldId)
{
    if (battlefield_id_ == battlefieldId && !textures_dirty_)
    {
        return;
    }
    battlefield_id_ = battlefieldId;
    profile_ = KysChess::BattleAtmosphere::profileForBattlefield(battlefieldId);
    textures_dirty_ = true;
    invalidateShadows();
}

void BattleAtmosphereRenderer::invalidateShadows()
{
    shadow_center_.reset();
    shadow_width_region_ = -1;
    shadow_sum_region_ = -1;
    cast_shadows_.clear();
}

void BattleAtmosphereRenderer::updateCastShadows(
    const KysChess::BiomeKitScenePlan* plan,
    Point cameraCell,
    int viewWidthRegion,
    int viewSumRegion)
{
    if (!plan)
    {
        invalidateShadows();
        return;
    }
    if (shadow_center_ && shadow_center_->x == cameraCell.x && shadow_center_->y == cameraCell.y
        && shadow_width_region_ == viewWidthRegion && shadow_sum_region_ == viewSumRegion)
    {
        return;
    }
    shadow_center_ = cameraCell;
    shadow_width_region_ = viewWidthRegion;
    shadow_sum_region_ = viewSumRegion;
    KysChess::BattleAtmosphere::buildCastShadows(
        *plan, profile_, cameraCell, viewWidthRegion, viewSumRegion, cast_shadows_);
}

BattleAtmosphereRenderer::TexturePtr BattleAtmosphereRenderer::createRgbaTexture(
    Engine* engine, int width, int height, const std::vector<std::uint8_t>& rgba, BlendMode blend)
{
    auto* renderer = engine ? engine->getRenderer() : nullptr;
    if (!renderer)
    {
        return TexturePtr{ nullptr, SDL_DestroyTexture };
    }
    Texture* raw = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height);
    if (!raw)
    {
        return TexturePtr{ nullptr, SDL_DestroyTexture };
    }
    SDL_UpdateTexture(raw, nullptr, rgba.data(), width * 4);
    SDL_SetTextureBlendMode(raw, static_cast<SDL_BlendMode>(blend));
    SDL_SetTextureScaleMode(raw, SDL_SCALEMODE_LINEAR);
    return TexturePtr{ raw, SDL_DestroyTexture };
}

void BattleAtmosphereRenderer::ensureResources(Engine* engine)
{
    if (!soft_shadow_tex_)
    {
        soft_shadow_tex_ = createRgbaTexture(
            engine,
            KysChess::BattleAtmosphere::kShadowTextureSize,
            KysChess::BattleAtmosphere::kShadowTextureSize,
            KysChess::BattleAtmosphere::generateSoftShadowRgba(),
            BLENDMODE_BLEND);
    }
    if (!sun_shaft_tex_)
    {
        sun_shaft_tex_ = createRgbaTexture(
            engine,
            KysChess::BattleAtmosphere::kSunShaftTextureW,
            KysChess::BattleAtmosphere::kSunShaftTextureH,
            KysChess::BattleAtmosphere::generateSunShaftRgba(),
            BLENDMODE_ADD);
    }
    if (!weather_atlas_tex_)
    {
        weather_atlas_tex_ = createRgbaTexture(
            engine,
            KysChess::BattleAtmosphere::kWeatherAtlasW,
            KysChess::BattleAtmosphere::kWeatherAtlasH,
            KysChess::BattleAtmosphere::generateWeatherAtlasRgba(),
            BLENDMODE_BLEND);
    }
    if (textures_dirty_)
    {
        cloud_shadow_tex_ = profile_.enableCloudShadows
            ? createRgbaTexture(
                engine,
                KysChess::BattleAtmosphere::kCloudTextureSize,
                KysChess::BattleAtmosphere::kCloudTextureSize,
                KysChess::BattleAtmosphere::generateCloudShadowRgba(profile_),
                BLENDMODE_MOD)
            : TexturePtr{ nullptr, SDL_DestroyTexture };
        textures_dirty_ = false;
    }
}

void BattleAtmosphereRenderer::drawGroundShadows(
    Engine* engine, const Rect& baseRect0, const Rect& rect1, int viewW, int viewH)
{
    if (!engine || cast_shadows_.empty() || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);
    if (!soft_shadow_tex_)
    {
        return;
    }
    vertices_.clear();
    indices_.clear();
    KysChess::BattleAtmosphere::appendCastShadowGeometry(
        cast_shadows_,
        profile_,
        static_cast<float>(baseRect0.x),
        static_cast<float>(baseRect0.y),
        static_cast<float>(rect1.x),
        static_cast<float>(rect1.y),
        static_cast<float>(viewW),
        static_cast<float>(viewH),
        vertices_,
        indices_);
    if (!indices_.empty())
    {
        engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
    }
}

void BattleAtmosphereRenderer::drawSceneOverlay(
    Engine* engine,
    int viewW,
    int viewH,
    float worldOriginX,
    float worldOriginY,
    float timeSeconds)
{
    if (!engine || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);
    const float fw = static_cast<float>(viewW);
    const float fh = static_cast<float>(viewH);

    // 1. Drifting sunlit cloud shadows (SDL_BLENDMODE_MOD) — 1 batched draw call.
    if (profile_.enableCloudShadows && cloud_shadow_tex_)
    {
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendCloudShadowGeometry(
            profile_, fw, fh, worldOriginX, worldOriginY, timeSeconds, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(cloud_shadow_tex_.get(), vertices_, indices_);
        }
    }

    // 2. Cavern warm flickering torchlight pools (SDL_BLENDMODE_ADD on soft radial texture).
    if (profile_.enableCavernTorches && soft_shadow_tex_)
    {
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendCavernTorchGeometry(
            fw, fh, worldOriginX, worldOriginY, timeSeconds, vertices_, indices_);
        if (!indices_.empty())
        {
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_ADD);
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
        }
    }

    // 3. Subtle diagonal sunlight shafts (SDL_BLENDMODE_ADD) — 1 batched draw call.
    if (profile_.sunShaftCount > 0 && profile_.sunShaftAlpha > 0 && sun_shaft_tex_)
    {
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendSunShaftGeometry(
            profile_, fw, fh, timeSeconds, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(sun_shaft_tex_.get(), vertices_, indices_);
        }
    }

    // 4. Lightweight biome weather particles — 1 batched draw call.
    if (profile_.particleCount > 0 && weather_atlas_tex_)
    {
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendWeatherParticleGeometry(
            profile_, fw, fh, worldOriginX, worldOriginY, timeSeconds, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(weather_atlas_tex_.get(), vertices_, indices_);
        }
    }
}
