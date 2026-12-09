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

namespace
{
SDL_BlendMode shadowMaskTintBlend()
{
    static const SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_DST_ALPHA,
        SDL_BLENDFACTOR_ZERO,
        SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ZERO,
        SDL_BLENDFACTOR_ONE,
        SDL_BLENDOPERATION_ADD);
    return mode;
}

SDL_BlendMode shadowMaskLiftBlend()
{
    static const SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE_MINUS_DST_ALPHA,
        SDL_BLENDFACTOR_ONE,
        SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ONE,
        SDL_BLENDFACTOR_ZERO,
        SDL_BLENDOPERATION_ADD);
    return mode;
}
}

bool BattleAtmosphereRenderer::ensureShadowBuffer(SDL_Renderer* renderer, int viewW, int viewH)
{
    if (!renderer || viewW <= 0 || viewH <= 0)
    {
        return false;
    }
    if (shadow_buffer_checked_ && !shadow_buffer_supported_)
    {
        return false;
    }
    if (shadow_buffer_tex_ && shadow_buf_w_ == viewW && shadow_buf_h_ == viewH)
    {
        return true;
    }
    if (!shadow_buffer_checked_)
    {
        shadow_buffer_checked_ = true;
        SDL_BlendMode prevBlend = SDL_BLENDMODE_BLEND;
        SDL_GetRenderDrawBlendMode(renderer, &prevBlend);
        const bool ok1 = SDL_SetRenderDrawBlendMode(renderer, shadowMaskTintBlend());
        const bool ok2 = ok1 && SDL_SetRenderDrawBlendMode(renderer, shadowMaskLiftBlend());
        SDL_SetRenderDrawBlendMode(renderer, prevBlend);
        shadow_buffer_supported_ = ok2;
        if (!shadow_buffer_supported_)
        {
            return false;
        }
    }
    Texture* raw = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, viewW, viewH);
    if (!raw)
    {
        return false;
    }
    SDL_SetTextureBlendMode(raw, SDL_BLENDMODE_MOD);
    SDL_SetTextureScaleMode(raw, SDL_SCALEMODE_LINEAR);
    shadow_buffer_tex_.reset(raw);
    shadow_buf_w_ = viewW;
    shadow_buf_h_ = viewH;
    return true;
}

void BattleAtmosphereRenderer::resolveAndCompositeShadowBuffer(
    SDL_Renderer* renderer,
    SDL_Texture* prevTarget,
    bool prevClipEnabled,
    const SDL_Rect& prevClip,
    SDL_Color shadowTint)
{
    // Convert accumulated non-stacking coverage (0, 0, 0, cov) into (cov * tint + (1 - cov) * 255, 255)
    // so a single SDL_BLENDMODE_MOD composite multiplies shaded ground cleanly with zero double-darkening.
    SDL_SetRenderDrawBlendMode(renderer, shadowMaskTintBlend());
    SDL_SetRenderDrawColor(renderer, shadowTint.r, shadowTint.g, shadowTint.b, 255);
    SDL_RenderFillRect(renderer, nullptr);

    SDL_SetRenderDrawBlendMode(renderer, shadowMaskLiftBlend());
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderFillRect(renderer, nullptr);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderTarget(renderer, prevTarget);
    if (prevClipEnabled)
    {
        SDL_SetRenderClipRect(renderer, &prevClip);
    }
    SDL_SetTextureBlendMode(shadow_buffer_tex_.get(), SDL_BLENDMODE_MOD);
    SDL_RenderTexture(renderer, shadow_buffer_tex_.get(), nullptr, nullptr);
}

void BattleAtmosphereRenderer::drawClassicGroundLighting(
    Engine* engine,
    const KysChess::BiomeKitScenePlan* plan,
    const Rect& baseRect0,
    const Rect& rect1,
    int viewW,
    int viewH,
    double timeSeconds,
    std::span<const KysChess::BattleSilhouetteCaster> silhouetteCasters)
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

    // 1. Non-stacking directional ground shadows (walls + real sprite silhouettes), multiplied once via SDL_BLENDMODE_MOD.
    shadow_buffer_active_ = false;
    const auto dyn = KysChess::BattleAtmosphere::evaluateDynamicState(profile_, timeSeconds);
    const bool hasWallsOrFallback = !cast_shadows_.empty() && soft_shadow_tex_;
    const bool hasSilhouettes = !silhouetteCasters.empty();
    auto* renderer = engine->getRenderer();
    if ((hasWallsOrFallback || hasSilhouettes) && renderer)
    {
        if (ensureShadowBuffer(renderer, viewW, viewH))
        {
            SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
            const bool prevClipEnabled = SDL_RenderClipEnabled(renderer);
            SDL_Rect prevClip{};
            if (prevClipEnabled)
            {
                SDL_GetRenderClipRect(renderer, &prevClip);
            }

            if (SDL_SetRenderTarget(renderer, shadow_buffer_tex_.get()))
            {
                shadow_buffer_active_ = true;
                SDL_SetRenderClipRect(renderer, nullptr);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
                SDL_RenderClear(renderer);

                if (hasWallsOrFallback)
                {
                    KysChess::BattleAtmosphere::buildCastShadowQuads(
                        cast_shadows_, profile_, ground_quads_, dyn.sunlightFactor, true, true);
                    vertices_.clear();
                    indices_.clear();
                    KysChess::BattleAtmosphere::appendClassicGroundQuads(
                        ground_quads_, baseX, baseY, dstX, dstY, fw, fh, vertices_, indices_);
                    if (!indices_.empty())
                    {
                        engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
                    }
                }

                // Batch consecutive sprite silhouettes sharing an SDL_Texture* (e.g. sprite atlas pages).
                SDL_Texture* batchTex = nullptr;
                float batchTexW = 0.0f;
                float batchTexH = 0.0f;
                vertices_.clear();
                indices_.clear();
                auto flushSilhouetteBatch = [&]() {
                    if (!batchTex || indices_.empty())
                    {
                        vertices_.clear();
                        indices_.clear();
                        return;
                    }
                    SDL_BlendMode prevBlend = SDL_BLENDMODE_BLEND;
                    SDL_GetTextureBlendMode(batchTex, &prevBlend);
                    if (prevBlend != SDL_BLENDMODE_BLEND)
                    {
                        SDL_SetTextureBlendMode(batchTex, SDL_BLENDMODE_BLEND);
                    }
                    engine->renderTexturedGeometry(batchTex, vertices_, indices_);
                    if (prevBlend != SDL_BLENDMODE_BLEND)
                    {
                        SDL_SetTextureBlendMode(batchTex, prevBlend);
                    }
                    vertices_.clear();
                    indices_.clear();
                };
                for (const auto& caster : silhouetteCasters)
                {
                    if (!caster.texture) continue;
                    if (caster.texture != batchTex)
                    {
                        flushSilhouetteBatch();
                        batchTex = caster.texture;
                        batchTexW = 0.0f;
                        batchTexH = 0.0f;
                        SDL_GetTextureSize(batchTex, &batchTexW, &batchTexH);
                    }
                    KysChess::BattleAtmosphere::appendClassicSilhouetteQuad(
                        caster, batchTexW, batchTexH, fw, fh, vertices_, indices_);
                }
                flushSilhouetteBatch();

                const SDL_Color shadowTint = KysChess::BattleAtmosphere::computeDynamicShadowTint(profile_, dyn.sunlightFactor);
                resolveAndCompositeShadowBuffer(renderer, prevTarget, prevClipEnabled, prevClip, shadowTint);
            }
        }
        if (!shadow_buffer_active_ && hasWallsOrFallback)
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
    double timeSeconds,
    std::span<const KysChess::BattlePaperSilhouetteCaster> silhouetteCasters)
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

    // 1. Perspective-projected non-stacking ground shadows (walls + real Paper billboard silhouettes, z = 0.75).
    shadow_buffer_active_ = false;
    const auto dyn = KysChess::BattleAtmosphere::evaluateDynamicState(profile_, timeSeconds);
    const bool hasWallsOrFallback = !cast_shadows_.empty() && soft_shadow_tex_;
    const bool hasSilhouettes = !silhouetteCasters.empty();
    auto* renderer = engine->getRenderer();
    if ((hasWallsOrFallback || hasSilhouettes) && renderer)
    {
        if (ensureShadowBuffer(renderer, viewW, viewH))
        {
            SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
            const bool prevClipEnabled = SDL_RenderClipEnabled(renderer);
            SDL_Rect prevClip{};
            if (prevClipEnabled)
            {
                SDL_GetRenderClipRect(renderer, &prevClip);
            }

            if (SDL_SetRenderTarget(renderer, shadow_buffer_tex_.get()))
            {
                shadow_buffer_active_ = true;
                SDL_SetRenderClipRect(renderer, nullptr);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
                SDL_RenderClear(renderer);

                if (hasWallsOrFallback)
                {
                    KysChess::BattleAtmosphere::buildCastShadowQuads(
                        cast_shadows_, profile_, ground_quads_, dyn.sunlightFactor, true, true);
                    vertices_.clear();
                    indices_.clear();
                    KysChess::BattleAtmosphere::appendPaperGroundQuads(
                        ground_quads_, 0.75f, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, 2);
                    if (!indices_.empty())
                    {
                        engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
                    }
                }

                SDL_Texture* batchTex = nullptr;
                float batchTexW = 0.0f;
                float batchTexH = 0.0f;
                ground_quads_.clear();
                auto flushPaperSilhouetteBatch = [&]() {
                    if (!batchTex || ground_quads_.empty())
                    {
                        ground_quads_.clear();
                        return;
                    }
                    vertices_.clear();
                    indices_.clear();
                    KysChess::BattleAtmosphere::appendPaperGroundQuads(
                        ground_quads_, 0.75f, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, 2);
                    if (!indices_.empty())
                    {
                        SDL_BlendMode prevBlend = SDL_BLENDMODE_BLEND;
                        SDL_GetTextureBlendMode(batchTex, &prevBlend);
                        if (prevBlend != SDL_BLENDMODE_BLEND)
                        {
                            SDL_SetTextureBlendMode(batchTex, SDL_BLENDMODE_BLEND);
                        }
                        engine->renderTexturedGeometry(batchTex, vertices_, indices_);
                        if (prevBlend != SDL_BLENDMODE_BLEND)
                        {
                            SDL_SetTextureBlendMode(batchTex, prevBlend);
                        }
                    }
                    ground_quads_.clear();
                };
                for (const auto& caster : silhouetteCasters)
                {
                    if (!caster.texture) continue;
                    if (caster.texture != batchTex)
                    {
                        flushPaperSilhouetteBatch();
                        batchTex = caster.texture;
                        batchTexW = 0.0f;
                        batchTexH = 0.0f;
                        SDL_GetTextureSize(batchTex, &batchTexW, &batchTexH);
                    }
                    KysChess::BattleGroundQuad quad{};
                    if (KysChess::BattleAtmosphere::buildPaperSilhouetteQuad(caster, batchTexW, batchTexH, quad))
                    {
                        ground_quads_.push_back(quad);
                    }
                }
                flushPaperSilhouetteBatch();

                const SDL_Color shadowTint = KysChess::BattleAtmosphere::computeDynamicShadowTint(profile_, dyn.sunlightFactor);
                resolveAndCompositeShadowBuffer(renderer, prevTarget, prevClipEnabled, prevClip, shadowTint);
            }
        }
        if (!shadow_buffer_active_ && hasWallsOrFallback)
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
