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

void BattleAtmosphereRenderer::configureSubMap(int submapId)
{
    const int key = -1000 - submapId;
    if (battlefield_id_ == key && !textures_dirty_)
    {
        return;
    }
    battlefield_id_ = key;
    profile_ = KysChess::BattleAtmosphere::profileForSubMap(submapId);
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
    int viewSumRegion,
    std::span<const std::int16_t> buildingHeights,
    int heightPixelScale,
    KysChess::BattleShadowLayout layout)
{
    if (!plan)
    {
        invalidateShadows();
        return;
    }
    if (shadow_center_ && shadow_center_->x == cameraCell.x && shadow_center_->y == cameraCell.y
        && shadow_width_region_ == viewWidthRegion && shadow_sum_region_ == viewSumRegion
        && shadow_layout_ == layout)
    {
        return;
    }
    shadow_center_ = cameraCell;
    shadow_width_region_ = viewWidthRegion;
    shadow_sum_region_ = viewSumRegion;
    shadow_layout_ = layout;
    KysChess::BattleAtmosphere::buildCastShadows(
        *plan, profile_, cameraCell, viewWidthRegion, viewSumRegion, cast_shadows_, buildingHeights, heightPixelScale, layout);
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
            KysChess::BattleAtmosphere::kShadowTextureW,
            KysChess::BattleAtmosphere::kShadowTextureH,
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

void BattleAtmosphereRenderer::drawClassicGroundLighting(
    Engine* engine,
    const KysChess::BiomeKitScenePlan* plan,
    const Rect& baseRect0,
    const Rect& rect1,
    int viewW,
    int viewH,
    double timeSeconds)
{
    if (!engine || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);
    const float baseX = static_cast<float>(baseRect0.x);
    const float baseY = static_cast<float>(baseRect0.y);
    const float dstX = static_cast<float>(rect1.x);
    const float dstY = static_cast<float>(rect1.y);
    const float fw = static_cast<float>(viewW);
    const float fh = static_cast<float>(viewH);

    // 1. Directional cast shadows on terrain (SDL_BLENDMODE_BLEND) — coupled to live cloud/sunlight state.
    const auto dyn = KysChess::BattleAtmosphere::evaluateDynamicState(profile_, timeSeconds);
    if (!cast_shadows_.empty() && soft_shadow_tex_)
    {
        KysChess::BattleAtmosphere::buildCastShadowQuads(cast_shadows_, profile_, ground_quads_, dyn.sunlightFactor);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendClassicGroundQuads(
            ground_quads_, baseX, baseY, dstX, dstY, fw, fh, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
        }
    }

    // 2. Cavern warm flickering torchlight pools on floor (SDL_BLENDMODE_ADD) — shaded by fog pass right after.
    if (profile_.enableCavernTorches && soft_shadow_tex_)
    {
        KysChess::BattleAtmosphere::buildCavernTorchQuads(plan, timeSeconds, ground_quads_);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendClassicGroundQuads(
            ground_quads_, baseX, baseY, dstX, dstY, fw, fh, vertices_, indices_);
        if (!indices_.empty())
        {
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_ADD);
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
        }
    }

    // 3. Terrain-clamped diagonal sunlit bands (SDL_BLENDMODE_ADD) — shaded by fog pass right after.
    if (profile_.sunShaftCount > 0 && profile_.sunShaftAlpha > 0 && sun_shaft_tex_)
    {
        KysChess::BattleAtmosphere::buildSunShaftQuads(profile_, timeSeconds, ground_quads_);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendClassicGroundQuads(
            ground_quads_, baseX, baseY, dstX, dstY, fw, fh, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(sun_shaft_tex_.get(), vertices_, indices_);
        }
    }
}

void BattleAtmosphereRenderer::drawPaperGroundLighting(
    Engine* engine,
    const KysChess::BiomeKitScenePlan* plan,
    const Camera& camera,
    int viewW,
    int viewH,
    double timeSeconds)
{
    if (!engine || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);
    const float fw = static_cast<float>(viewW);
    const float fh = static_cast<float>(viewH);
    const float nearPlane = camera.getNearPlane();
    auto depthFn = [&](Pointf worldPt) { return camera.getDepth(worldPt); };
    auto projectFn = [&](Pointf worldPt) { return camera.project(worldPt); };

    // 1. Perspective-projected directional ground shadows (z = 0.75, beneath area effects and fog).
    const auto dyn = KysChess::BattleAtmosphere::evaluateDynamicState(profile_, timeSeconds);
    if (!cast_shadows_.empty() && soft_shadow_tex_)
    {
        KysChess::BattleAtmosphere::buildCastShadowQuads(cast_shadows_, profile_, ground_quads_, dyn.sunlightFactor);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendPaperGroundQuads(
            ground_quads_, 0.75f, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, 2);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
        }
    }

    // 2. Perspective-projected cavern torchlight pools locked to cavern terrain (z = 0.90, shaded by Paper fog).
    if (profile_.enableCavernTorches && soft_shadow_tex_)
    {
        KysChess::BattleAtmosphere::buildCavernTorchQuads(plan, timeSeconds, ground_quads_);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendPaperGroundQuads(
            ground_quads_, 0.90f, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, 6);
        if (!indices_.empty())
        {
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_ADD);
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
        }
    }

    // 3. Perspective-projected diagonal sunlit bands locked to terrain (z = 0.90, shaded by Paper fog).
    if (profile_.sunShaftCount > 0 && profile_.sunShaftAlpha > 0 && sun_shaft_tex_)
    {
        KysChess::BattleAtmosphere::buildSunShaftQuads(profile_, timeSeconds, ground_quads_);
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendPaperGroundQuads(
            ground_quads_, 0.90f, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, 4);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(sun_shaft_tex_.get(), vertices_, indices_);
        }
    }
}

void BattleAtmosphereRenderer::drawSceneOverlay(
    Engine* engine,
    int viewW,
    int viewH,
    float worldOriginX,
    float worldOriginY,
    double timeSeconds,
    std::optional<Rect> clipRect)
{
    if (!engine || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);

    auto* renderer = engine->getRenderer();
    bool restoreClip = false;
    bool prevClipEnabled = false;
    SDL_Rect prevClip{};
    if (clipRect && renderer)
    {
        if (clipRect->w <= 0 || clipRect->h <= 0)
        {
            return;
        }
        prevClipEnabled = SDL_RenderClipEnabled(renderer);
        if (prevClipEnabled)
        {
            SDL_GetRenderClipRect(renderer, &prevClip);
        }
        const SDL_Rect sdlClip{ clipRect->x, clipRect->y, clipRect->w, clipRect->h };
        SDL_SetRenderClipRect(renderer, &sdlClip);
        restoreClip = true;
    }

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

    // 2. Sweeping diagonal aerial sunbeams (SDL_BLENDMODE_ADD) — 1 batched draw call.
    if (profile_.aerialRayCount > 0 && profile_.aerialRayAlpha > 0 && sun_shaft_tex_)
    {
        vertices_.clear();
        indices_.clear();
        KysChess::BattleAtmosphere::appendAerialSunRayGeometry(
            profile_, fw, fh, worldOriginX, worldOriginY, timeSeconds, vertices_, indices_);
        if (!indices_.empty())
        {
            engine->renderTexturedGeometry(sun_shaft_tex_.get(), vertices_, indices_);
        }
    }

    // 3. Lightweight biome weather particles (leaves, snow, incense, mountain rain streaks) — 1 batched draw call.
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

    if (restoreClip)
    {
        SDL_SetRenderClipRect(renderer, prevClipEnabled ? &prevClip : nullptr);
    }
}
