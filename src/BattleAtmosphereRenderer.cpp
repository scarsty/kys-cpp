#include "BattleAtmosphereRenderer.h"

#include <cassert>

void BattleAtmosphereRenderer::configure(
    const KysChess::ChessBattlefieldDefinition& battlefield,
    KysChess::BiomeThemeOverride theme,
    bool milestone)
{
    profile_ = KysChess::BattleAtmosphere::profileForBattlefield(battlefield, theme, milestone);
    invalidateShadows();
}

void BattleAtmosphereRenderer::configureSubMap(
    int submapId,
    KysChess::BiomeThemeOverride theme,
    bool milestone)
{
    profile_ = KysChess::BattleAtmosphere::profileForSubMap(submapId, theme, milestone);
    invalidateShadows();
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

BattleAtmosphereRenderer::CaveWallLight BattleAtmosphereRenderer::caveWallLight(
    int x, int y, const KysChess::BiomeKitCellLayers& wall, TextureWarpper* ornament)
{
    using namespace KysChess::CaveArt;
    using KysChess::CaveStyle;
    ensureResources(Engine::getInstance());
    CaveWallLight light;
    light.texture = cave_atlas_.get();
    light.edge = wall.caveLightEdge;
    const int offset = wall.caveLightOffset;
    light.mount = {x + (light.edge == 2 ? offset : 0), y - (light.edge == 1 ? offset : 0)};
    const auto tile = caveStyle() == CaveStyle::Observatory ? Crescent :
        caveStyle() == CaveStyle::Spring ? Lantern : Torch;
    light.source = {left(tile) + (1 + offset) * (size / 3), top(tile), size / 3, size};
    if (offset == 0 && ornament)
    {
        // Reuse just the crescent crown or lantern housing, leaving the pedestal behind.
        const auto rect = ornament->sourceRect();
        light.ornament = ornament->getTexture();
        light.crop = tile == Crescent ? Rect{rect.x + 85, rect.y + 73, 72, 72}
                                      : Rect{rect.x + 68, rect.y + 68, 64, 64};
        light.inset = tile == Crescent;
        light.ornamentSize = light.inset ? 26.f : 24.f;
    }
    return light;
}

void BattleAtmosphereRenderer::ensureResources(Engine* engine)
{
    if (!cave_atlas_ && preset() == KysChess::BattleAtmospherePreset::TreasureCavern
        && caveStyle() != KysChess::CaveStyle::Skylight && caveStyle() != KysChess::CaveStyle::Volcanic)
    {
        using namespace KysChess::CaveArt;
        cave_atlas_ = createRgbaTexture(engine, width, height, generateAtlas(), BLENDMODE_BLEND);
    }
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
}

namespace
{
bool verifyShadowMaskBlendingWithReadback(SDL_Renderer* renderer)
{
    // Verify with a tiny one-time 2x2 draw + readback that the active GPU/WebGL driver actually executes
    // alpha MAXIMUM + DST_ALPHA / ONE_MINUS_DST_ALPHA resolve without silently rejecting alpha blend equations
    // (e.g. WebGL 1 without EXT_blend_minmax where SDL_SetTextureBlendMode can still return true).
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    const bool prevClipEnabled = SDL_RenderClipEnabled(renderer);
    SDL_Rect prevClip{};
    if (prevClipEnabled)
    {
        SDL_GetRenderClipRect(renderer, &prevClip);
    }
    SDL_BlendMode prevDrawBlend = SDL_BLENDMODE_BLEND;
    SDL_GetRenderDrawBlendMode(renderer, &prevDrawBlend);

    auto restoreState = [&]() {
        SDL_SetRenderDrawBlendMode(renderer, prevDrawBlend);
        SDL_SetRenderTarget(renderer, prevTarget);
        if (prevClipEnabled)
        {
            SDL_SetRenderClipRect(renderer, &prevClip);
        }
        else
        {
            SDL_SetRenderClipRect(renderer, nullptr);
        }
    };

    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> probeTarget{
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 2, 2),
        SDL_DestroyTexture };
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> probeWhite{
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 2, 2),
        SDL_DestroyTexture };
    if (!probeTarget || !probeWhite)
    {
        restoreState();
        return false;
    }
    std::array<std::uint8_t, 2 * 2 * 4> whitePx{};
    whitePx.fill(255);
    if (!SDL_UpdateTexture(probeWhite.get(), nullptr, whitePx.data(), 2 * 4)
        || !SDL_SetTextureBlendMode(probeWhite.get(), KysChess::BattleAtmosphere::shadowMaskAccumBlend())
        || !SDL_SetRenderTarget(renderer, probeTarget.get()))
    {
        restoreState();
        return false;
    }
    SDL_SetRenderClipRect(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);

    const SDL_FColor halfAlpha{ 0.0f, 0.0f, 0.0f, 0.5f };
    const std::array<SDL_Vertex, 4> quad{
        SDL_Vertex{ { 0.0f, 0.0f }, halfAlpha, { 0.0f, 0.0f } },
        SDL_Vertex{ { 2.0f, 0.0f }, halfAlpha, { 1.0f, 0.0f } },
        SDL_Vertex{ { 2.0f, 2.0f }, halfAlpha, { 1.0f, 1.0f } },
        SDL_Vertex{ { 0.0f, 2.0f }, halfAlpha, { 0.0f, 1.0f } },
    };
    const std::array<int, 6> idx{ 0, 1, 2, 0, 2, 3 };
    bool ok = SDL_RenderGeometry(renderer, probeWhite.get(), quad.data(), 4, idx.data(), 6)
        && SDL_RenderGeometry(renderer, probeWhite.get(), quad.data(), 4, idx.data(), 6);
    if (ok)
    {
        ok = SDL_SetRenderDrawBlendMode(renderer, KysChess::BattleAtmosphere::shadowMaskTintBlend())
            && SDL_SetRenderDrawColor(renderer, 100, 100, 100, 255)
            && SDL_RenderFillRect(renderer, nullptr)
            && SDL_SetRenderDrawBlendMode(renderer, KysChess::BattleAtmosphere::shadowMaskLiftBlend())
            && SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255)
            && SDL_RenderFillRect(renderer, nullptr);
    }
    bool pixelValid = false;
    if (ok)
    {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> readback{
            SDL_RenderReadPixels(renderer, nullptr), SDL_DestroySurface };
        Uint8 r{}, g{}, b{}, a{};
        if (readback && SDL_ReadSurfacePixel(readback.get(), 0, 0, &r, &g, &b, &a))
        {
            // Non-stacking max(0.5, 0.5) = 0.5 resolves to 0.5*100 + 0.5*255 = 177.5 (stacked 0.75 would be ~139; rejected draw is 255).
            pixelValid = (r >= 168 && r <= 188 && g >= 168 && g <= 188 && b >= 168 && b <= 188);
        }
    }
    restoreState();
    return pixelValid;
}
}    // namespace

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
        shadow_buffer_supported_ = verifyShadowMaskBlendingWithReadback(renderer);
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
    // Convert accumulated max coverage (0, 0, 0, cov) into (cov * tint + (1 - cov) * 255, 255)
    // so a single SDL_BLENDMODE_MOD composite multiplies shaded ground cleanly with zero double-darkening.
    SDL_SetRenderDrawBlendMode(renderer, KysChess::BattleAtmosphere::shadowMaskTintBlend());
    SDL_SetRenderDrawColor(renderer, shadowTint.r, shadowTint.g, shadowTint.b, 255);
    SDL_RenderFillRect(renderer, nullptr);

    SDL_SetRenderDrawBlendMode(renderer, KysChess::BattleAtmosphere::shadowMaskLiftBlend());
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

void BattleAtmosphereRenderer::drawGroundLightingShared(
    Engine* engine,
    int viewW,
    int viewH,
    double timeSeconds,
    Pointf viewRight,
    bool hasSilhouettes,
    std::span<const KysChess::BattlePaperSilhouetteCaster> paperCasters,
    const auto& appendQuads, const auto& drawSilhouettes, const auto& drawAmbient)
{
    if (!engine || viewW <= 0 || viewH <= 0)
    {
        return;
    }
    ensureResources(engine);

    assert(shadow_key_);
    const auto& plan = *shadow_key_->plan;
    if (ambient_rgba_.empty())
    {
        // The same renderer can load different generated plans with the same theme.
        // Rebuild on map changes, never on camera movement or animation.
        using namespace KysChess;
        ambient_rgba_ = profile_.indoorFill
            ? BattleAtmosphere::generateRoomLightRgba(plan, profile_)
            : BattleAtmosphere::generateCloudShadowRgba(profile_);
        ambient_tex_ = createRgbaTexture(engine, BattleAtmosphere::kAmbientTextureSize,
            BattleAtmosphere::kAmbientTextureSize, ambient_rgba_, BLENDMODE_MOD);
    }
    shadow_buffer_active_ = false;
    const auto dyn = KysChess::BattleAtmosphere::evaluateDynamicState(profile_, timeSeconds);
    shadow_tint_ = KysChess::BattleAtmosphere::computeDynamicShadowTint(profile_, dyn.sunlightFactor);
    ambient_ = KysChess::BattleAtmosphere::ambientLayer(profile_, timeSeconds, dyn.cloudCover);

    // Non-stacking directional ground shadows, multiplied once via SDL_BLENDMODE_MOD.
    const bool hasWallsOrFallback = !cast_shadows_.empty() && soft_shadow_tex_;
    auto* renderer = engine->getRenderer();
    if ((hasWallsOrFallback || hasSilhouettes) && renderer)
    {
        auto drawGroundShadows = [&](bool maskMode) {
            if (!soft_shadow_tex_ || !hasWallsOrFallback) return;
            KysChess::BattleAtmosphere::buildCastShadowQuads(
                cast_shadows_, profile_, ground_quads_, dyn.sunlightFactor, maskMode, maskMode);
            appendQuads(0.75f, 2);
            if (indices_.empty()) return;
            if (maskMode) SDL_SetTextureBlendMode(soft_shadow_tex_.get(), KysChess::BattleAtmosphere::shadowMaskAccumBlend());
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            if (maskMode) SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
        };
        // Linear reconstruction softens fine cast edges; the sole crease remains full resolution.
        if (ensureShadowBuffer(renderer, (viewW + 1) / 2, (viewH + 1) / 2))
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
                SDL_SetRenderScale(renderer, float(shadow_buf_w_) / viewW, float(shadow_buf_h_) / viewH);

                const SDL_BlendMode accumBlend = KysChess::BattleAtmosphere::shadowMaskAccumBlend();
                drawGroundShadows(true);

                if (hasSilhouettes)
                {
                    drawSilhouettes(accumBlend);
                }

                SDL_SetRenderScale(renderer, 1, 1);
                resolveAndCompositeShadowBuffer(renderer, prevTarget, prevClipEnabled, prevClip, shadow_tint_);
            }
        }
        if (!shadow_buffer_active_) drawGroundShadows(false);
    }

    // Tint static and animated terrain together, before local emission. Lamps illuminate
    // even the shaded side of their own posts, but stay beneath fog, feet and effects.
    drawAmbient();
    if (soft_shadow_tex_)
    {
        KysChess::BattleAtmosphere::buildStageLights(cast_shadows_, profile_, timeSeconds, ground_quads_, stage_shafts_);
        KysChess::BattleAtmosphere::appendSceneLights(plan, shadow_key_->layout, profile_, timeSeconds,
            ground_quads_, stage_shafts_);
        if (!ground_quads_.empty())
        {
            appendQuads(.9f, 4);
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_ADD);
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
        }
        if (sun_shaft_tex_ && !stage_shafts_.empty())
        {
            ground_quads_.swap(stage_shafts_);
            appendQuads(.9f, 4);
            engine->renderTexturedGeometry(sun_shaft_tex_.get(), vertices_, indices_);
        }
    }

    if (cave_atlas_ && caveStyle() == KysChess::CaveStyle::Spring)
    {
        KysChess::BattleAtmosphere::buildCaveDetails(plan, shadow_key_->layout, profile_, timeSeconds, viewRight, ground_quads_);
        if (!ground_quads_.empty())
        {
            appendQuads(1.f, 4);
            engine->renderTexturedGeometry(cave_atlas_.get(), vertices_, indices_);
        }
    }

    // Subtle sole grounding crease in Paper 2.5D so characters remain readable inside deep wall shadows.
    if (soft_shadow_tex_ && !paperCasters.empty())
    {
        ground_quads_.clear();
        for (const auto& caster : paperCasters)
        {
            if (caster.contactRadius > 0.0f && caster.contactOpacity > 0.0f && caster.opacity > 0.0f)
            {
                ground_quads_.push_back(KysChess::BattleAtmosphere::paperContactShadow(caster, false));
            }
        }
        if (!ground_quads_.empty())
        {
            appendQuads(0.85f, 2);
            if (!indices_.empty())
            {
                SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
                engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
            }
        }
    }
}

void BattleAtmosphereRenderer::drawClassicGroundLighting(
    Engine* engine,
    const Rect& baseRect0,
    const Rect& rect1,
    int viewW,
    int viewH,
    double timeSeconds,
    std::span<const KysChess::BattleSilhouetteCaster> silhouetteCasters)
{
    const float baseX = static_cast<float>(baseRect0.x);
    const float baseY = static_cast<float>(baseRect0.y);
    const float dstX = static_cast<float>(rect1.x);
    const float dstY = static_cast<float>(rect1.y);
    const float fw = static_cast<float>(viewW);
    const float fh = static_cast<float>(viewH);

    drawGroundLightingShared(
        engine,
        viewW,
        viewH,
        timeSeconds,
        {1, 0, 0},
        !silhouetteCasters.empty(),
        {},
        [&](float, int) {
            vertices_.clear();
            indices_.clear();
            KysChess::BattleAtmosphere::appendClassicGroundQuads(
                ground_quads_, baseX, baseY, dstX, dstY, fw, fh, vertices_, indices_);
        },
        [&](SDL_BlendMode accumBlend) {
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
                SDL_SetTextureBlendMode(batchTex, accumBlend);
                engine->renderTexturedGeometry(batchTex, vertices_, indices_);
                SDL_SetTextureBlendMode(batchTex, prevBlend);
                vertices_.clear();
                indices_.clear();
            };
            for (bool radial : { false, true })
            {
                for (const auto& caster : silhouetteCasters)
                {
                    if (!caster.texture) continue;
                    auto* texture = radial ? soft_shadow_tex_.get() : caster.texture;
                    if (!texture) continue;
                    if (texture != batchTex)
                    {
                        flushSilhouetteBatch();
                        batchTex = texture;
                        batchTexW = static_cast<float>(texture->w);
                        batchTexH = static_cast<float>(texture->h);
                    }
                    KysChess::BattleAtmosphere::appendClassicSilhouetteQuad(
                        sunLight(), caster, radial, batchTexW, batchTexH, fw, fh, vertices_, indices_);
                }
            }
            flushSilhouetteBatch();
            // Merge tight foot grounding ellipses into the same non-stacking shadow mask so they share exact tint with zero double-darkening.
            if (soft_shadow_tex_)
            {
                vertices_.clear();
                indices_.clear();
                for (const auto& caster : silhouetteCasters)
                {
                    KysChess::BattleAtmosphere::appendClassicContactShadowQuad(caster, fw, fh, vertices_, indices_, true);
                }
                if (!indices_.empty())
                {
                    SDL_SetTextureBlendMode(soft_shadow_tex_.get(), accumBlend);
                    engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
                    SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
                }
            }
        },
        [&] {
            if (!ambient_tex_) return;
            vertices_.clear();
            indices_.clear();
            KysChess::BattleAtmosphere::appendAmbientGeometry(
                ambient_, float(baseRect0.w), float(baseRect0.h), baseX, baseY, vertices_, indices_);
            for (auto& vertex : vertices_)
            {
                vertex.position.x += dstX;
                vertex.position.y += dstY;
            }
            engine->renderTexturedGeometry(ambient_tex_.get(), vertices_, indices_);
        });

    // Subtle under-sole grounding crease in Classic 2D screen space for characters standing inside deep wall/cloud shade.
    if (soft_shadow_tex_ && !silhouetteCasters.empty())
    {
        vertices_.clear();
        indices_.clear();
        for (const auto& caster : silhouetteCasters)
        {
            KysChess::BattleAtmosphere::appendClassicContactShadowQuad(caster, fw, fh, vertices_, indices_, false);
        }
        if (!indices_.empty())
        {
            SDL_SetTextureBlendMode(soft_shadow_tex_.get(), SDL_BLENDMODE_BLEND);
            engine->renderTexturedGeometry(soft_shadow_tex_.get(), vertices_, indices_);
        }
    }
}

void BattleAtmosphereRenderer::drawPaperGroundLighting(
    Engine* engine,
    const Camera& camera,
    int viewW,
    int viewH,
    double timeSeconds,
    std::span<const GroundReceiver> receivers,
    std::span<const int> groundIndices,
    std::span<const KysChess::BattlePaperSilhouetteCaster> silhouetteCasters)
{
    const float fw = static_cast<float>(viewW);
    const float fh = static_cast<float>(viewH);
    const float nearPlane = camera.getNearPlane();
    auto depthFn = [&](Pointf worldPt) { return camera.getDepth(worldPt); };
    auto projectFn = [&](Pointf worldPt) { return camera.project(worldPt); };

    drawGroundLightingShared(
        engine,
        viewW,
        viewH,
        timeSeconds,
        camera.right(),
        !silhouetteCasters.empty(),
        silhouetteCasters,
        [&](float zOffset, int subdivisions) {
            vertices_.clear();
            indices_.clear();
            KysChess::BattleAtmosphere::appendPaperGroundQuads(
                ground_quads_, zOffset, nearPlane, fw, fh, depthFn, projectFn, vertices_, indices_, subdivisions);
        },
        [&](SDL_BlendMode accumBlend) {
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
                    SDL_SetTextureBlendMode(batchTex, accumBlend);
                    engine->renderTexturedGeometry(batchTex, vertices_, indices_);
                    SDL_SetTextureBlendMode(batchTex, prevBlend);
                }
                ground_quads_.clear();
            };
            for (bool radial : { false, true })
            {
                for (const auto& caster : silhouetteCasters)
                {
                    if (!caster.texture) continue;
                    auto* texture = radial ? soft_shadow_tex_.get() : caster.texture;
                    if (!texture) continue;
                    if (texture != batchTex)
                    {
                        flushPaperSilhouetteBatch();
                        batchTex = texture;
                        batchTexW = static_cast<float>(texture->w);
                        batchTexH = static_cast<float>(texture->h);
                    }
                    KysChess::BattleGroundQuad quad{};
                    if (KysChess::BattleAtmosphere::buildPaperSilhouetteQuad(sunLight(), caster, radial, batchTexW, batchTexH, quad))
                    {
                        ground_quads_.push_back(quad);
                    }
                }
            }
            flushPaperSilhouetteBatch();
            // Merge tight foot grounding ellipses into the non-stacking shadow mask for seamless tint matching.
            if (soft_shadow_tex_)
            {
                ground_quads_.clear();
                for (const auto& caster : silhouetteCasters)
                {
                    if (caster.contactRadius > 0.0f && caster.opacity > 0.0f)
                    {
                        ground_quads_.push_back(KysChess::BattleAtmosphere::paperContactShadow(caster, true));
                    }
                }
                if (!ground_quads_.empty())
                {
                    batchTex = soft_shadow_tex_.get();
                    flushPaperSilhouetteBatch();
                }
            }
        },
        [&] {
            // Reuse the terrain projection and horizon fade, never tint the sky or cached mesh.
            if (groundIndices.empty()) return;
            vertices_.clear();
            for (const auto& p : receivers)
                vertices_.push_back({p.screen, ambient_.sample(ambient_rgba_, p.world, p.opacity), {}});
            engine->renderColoredMesh(vertices_, groundIndices, BLENDMODE_MOD);
        });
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

    // Lightweight biome weather particles (leaves, snow, incense, mountain rain streaks) — 1 batched draw call.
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
