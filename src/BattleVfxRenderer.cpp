#include "BattleVfxRenderer.h"
#include "BattleAtmosphere.h"
#include "Engine.h"
#include "TextureManager.h"
#include "ChessEftIds.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "Camera.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <format>

namespace
{
void drawAdditiveTextureMesh(Texture* texture, std::span<const FPoint> destination,
    std::span<const FPoint> source, std::span<const Color> colors, std::span<const int> indices,
    std::vector<int>& litIndices)
{
    BattleSceneRenderMath::collectLitTriangles(colors, indices, litIndices);
    if (litIndices.empty()) return;
    SDL_BlendMode previousBlend{};
    SDL_GetTextureBlendMode(texture, &previousBlend);
    // SDL geometry rendering already uses vertex colors, so texture color and alpha modulation are unnecessary.
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_ADD);
    Engine::getInstance()->renderTextureMesh(texture, destination, source, colors, litIndices);
    SDL_SetTextureBlendMode(texture, previousBlend);
}
}

void BattleWaveRenderer::draw(const BattleAttackEffect& effect,
    const std::function<std::optional<Pointf>(Pointf)>& project)
{
    using namespace KysChess::Battle;
    if (!effect.WugongVfx || !isBattleWave(effect.AttackForm) || effect.WugongPhase != BattleVfxPhase::Flight) return;
    const float radius = (effect.Pos - effect.TravelOrigin).norm();
    const bool ownWave = effect.WugongVfx->wave.has_value();
    const BattleVfxClip clip = ownWave ? *effect.WugongVfx->wave : battleCommonVfxClip(BattleCommonVfx::DefaultWave);
    if (clip.count <= 0 || clip.alpha <= 0.0f) return;
    const auto waveAlpha = static_cast<uint8_t>(
        std::round(battleAttackRenderAlpha(effect) * std::clamp(clip.alpha, 0.0f, 1.0f)));
    if (waveAlpha == 0) return;
    auto* textures = TextureManager::getInstance();
    const int frameIndex = clip.start + (effect.Frame < 0 ? 0 : effect.Frame % clip.count);
    auto* texture = ownWave ? textures->getTexture(battleVfxGroupPath(effect.WugongVfx->id), frameIndex)
                            : textures->getTexture(BattleCommonVfxGroup, frameIndex);
    if (!texture) return;
    texture->load();
    if (!texture->getTexture()) return;
    // The ribbon texture's bright ridge sits at u=0.5; the world mesh center matches the authoritative arc wavefront.
    constexpr int Columns = 4;
    constexpr int RingRows = 96;
    const bool ring = effect.AttackForm == BattleAttackForm::Ring;
    const int rows = ring ? RingRows : 24;
    static constexpr auto indices = [] {
        std::array<int, RingRows * Columns * 6> result{};
        BattleSceneRenderMath::writeGridIndices(Columns, RingRows, result);
        return result;
    }();
    static const auto ringDirections = [] {
        std::array<Pointf, RingRows + 1> directions;
        for (int row = 0; row <= RingRows; ++row)
            directions[row] = battleWaveFrontDirection(BattleAttackForm::Ring, {}, float(row) / RingRows, 0);
        return directions;
    }();
    const auto atlasOrigin = texture->sourceOrigin();
    std::array<float, Columns + 1> radii, sourceX;
    for (int column = 0; column <= Columns; ++column)
    {
        const float u = float(column) / Columns;
        radii[column] = std::max(0.0f, radius + (u - .5f) * 28 * battleFormVfxScale(effect.AttackForm));
        sourceX[column] = atlasOrigin.x + u * texture->w;
    }
    const int vertexCount = (rows + 1) * (Columns + 1);
    destination_.resize(vertexCount);
    source_.resize(vertexCount);
    const auto origin = effect.TravelOrigin + Pointf{0, 0, 2};
    for (int row = 0; row <= rows; ++row)
    {
        const float v = float(row) / rows;
        const auto direction = ring ? ringDirections[row]
            : battleWaveFrontDirection(effect.AttackForm, effect.RenderDirection, v, effect.FanSlope);
        const float sourceY = atlasOrigin.y + v * texture->h;
        for (int column = 0; column <= Columns; ++column)
        {
            const float radial = radii[column];
            const auto point = project(origin + Pointf{direction.x * radial, direction.y * radial});
            if (!point) return;
            const int index = row * (Columns + 1) + column;
            destination_[index] = {point->x, point->y};
            source_[index] = {sourceX[column], sourceY};
        }
    }
    const auto indexCount = static_cast<std::size_t>(rows * Columns * 6);
    Engine::getInstance()->renderTextureMesh(texture->getTexture(), destination_, source_,
        Color{255, 255, 255, waveAlpha}, std::span{indices}.first(indexCount));
}

void drawBattleAttackEffect(const BattleAttackEffect& effect, Pointf position,
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
    const std::function<std::optional<Pointf>(Pointf)>& projectPoint,
    std::pmr::memory_resource* frameMemory)
{
    using KysChess::Battle::BattleAttackForm;
    if (effect.AttackForm == BattleAttackForm::Chain && effect.WugongPhase == BattleVfxPhase::Flight)
    {
        const auto color = battleAttackLightColor(effect);
        drawBattleProjectedVfx(battleConductionGeometry(effect.TravelOrigin + Pointf{0, 0, BattleQiHeight},
            effect.TravelTarget + Pointf{0, 0, BattleQiHeight}, effect.Frame, effect.VisualAttackId,
            {color.r, color.g, color.b, 255}, battleAttackRenderAlpha(effect) / 255.0f), projectPoint, frameMemory);
        if (effect.WugongVfx)
        {
            const auto direction = effect.TravelTarget - effect.TravelOrigin;
            const auto point = project(effect.TravelTarget + Pointf{0, 0, BattleQiHeight}, direction);
            if (point)
                drawBattleWugongSprite(*effect.WugongVfx, BattleVfxPhase::Flight, effect.Frame, effect.TotalFrame,
                    point->anchor, point->scale * .48f * battleFormVfxScale(effect.AttackForm), point->angle, 1, battleAttackRenderAlpha(effect) / 255.0f);
        }
        return;
    }
    float spriteScale = battleFormVfxScale(effect.AttackForm);
    if (effect.WugongPhase == BattleVfxPhase::Impact)
    {
        if (usesOrdinaryRangedArt(effect)) spriteScale *= effect.UltimateCast ? .86f : .76f;
        else if (effect.UltimateCast) spriteScale *= 1.20f;
    }
    for (auto sample : battleAttackSpriteSamples(effect, position, frameMemory))
    {
        auto direction = sample.direction;
        direction.normXYTo(1);
        const auto point = project(sample.position, direction);
        if (!point) continue;
        if (effect.WugongVfx)
        {
            const auto phase = effect.WugongPhase;
            const auto draw = [&](int frame, float angle, float scale, float opacity) {
                drawBattleWugongSprite(*effect.WugongVfx, phase, frame, effect.TotalFrame,
                    point->anchor, point->scale * spriteScale * scale, angle, sample.reveal,
                    sample.alpha / 255.0f * opacity, effect.Through != 0);
            };
            if (phase == BattleVfxPhase::Impact && effect.CrossCutDirection)
            {
                auto casterDirection = *effect.CrossCutDirection;
                casterDirection.normXYTo(1);
                const auto caster = project(sample.position, casterDirection);
                const float firstAngle = caster ? caster->angle : point->angle;
                // Keep two distinct blade arcs for same-side pincers; use actual projected angles when arriving from opposite sides.
                const float cant = std::abs(std::sin(firstAngle - point->angle)) < .5f ? .55f : 0.0f;
                draw(effect.Frame + 2, firstAngle - cant, .78f, .72f);
                draw(effect.Frame, point->angle + cant, .84f, 1);
            }
            else draw(effect.Frame, point->angle, 1, 1);
        }
        else if (effect.CommonVfx && effect.TotalEffectFrame > 0)
            drawBattleVfxSprite(*effect.CommonVfx,
                effect.FollowUnitId >= 0 ? std::min(effect.Frame, effect.TotalEffectFrame - 1) : effect.Frame % effect.TotalEffectFrame,
                point->anchor, point->scale, point->angle, sample.reveal, sample.alpha / 255.0f);
    }
}

void drawBattleGroundSlam(const BattleGroundSlamWave& wave,
    const std::function<std::optional<Pointf>(Pointf)>& project)
{
    const auto anchor = project(wave.position);
    const auto x = project(wave.position + Pointf{96, 0, 0});
    const auto y = project(wave.position + Pointf{0, 96, 0});
    if (!anchor || !x || !y) return;
    const float scale = std::max((*x - *anchor).norm(), (*y - *anchor).norm()) / 96;
    const std::array sprites{BattleGroundSlam::sprite(wave)};
    drawBattleVfxSprites(sprites, *anchor, scale);
}

void BattleLightingRenderer::drawSurface(Texture* texture, const BattleFogOfWar& lighting,
    std::span<const Pointf> world, std::span<const FPoint> destination,
    std::span<const FPoint> source, std::span<const int> indices, bool ground, std::uint8_t alpha)
{
    if (alpha == 0 || world.empty() || !lighting.hasLights()) return;
    Pointf minimum = world.front(), maximum = world.front();
    for (const auto& point : world)
    {
        minimum.x = std::min(minimum.x, point.x);
        minimum.y = std::min(minimum.y, point.y);
        minimum.z = std::min(minimum.z, point.z);
        maximum.x = std::max(maximum.x, point.x);
        maximum.y = std::max(maximum.y, point.y);
        maximum.z = std::max(maximum.z, point.z);
    }
    if (!lighting.hasLightInBounds(minimum, maximum, ground)) return;
    diffuse_.resize(world.size());
    bool anyDiffuse{};
    for (std::size_t i = 0; i < world.size(); ++i)
    {
        auto color = lighting.surfaceLight(world[i], ground).diffuse;
        color.a = alpha;
        diffuse_[i] = color;
        if (BattleSceneRenderMath::hasLightColor(color)) anyDiffuse = true;
    }
    if (!anyDiffuse) return;
    drawAdditiveTextureMesh(texture, destination, source, diffuse_, indices, lit_indices_);
}

template <typename Project>
void BattleLightingRenderer::drawActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const Project& project, std::uint8_t alpha, float cellSize,
    const std::function<void()>& beforeDraw, float spriteScale, const Camera* nearClipCamera, int frameIndex)
{
    if (alpha == 0 || !lighting.hasLights()) return;
    const float logicalW = float(texture.w) * spriteScale;
    const float logicalH = float(texture.h) * spriteScale;
    float minLocalX = -float(texture.dx), maxLocalX = logicalW - float(texture.dx);
    // The additive layer must share the base billboard's pivot, including trimmed fight frames.
    const float top = nearClipCamera
        ? BattleSceneRenderMath::groundedSilhouetteTop(float(texture.dy), spriteScale, texture.alphaBounds())
        : float(texture.dy);
    float minLocalZ = top - logicalH, maxLocalZ = top;
    if (const auto& bounds = texture.alphaBounds())
    {
        if (bounds->w == 0 || bounds->h == 0) return;
        const float pad = cellSize + 1.0f;
        minLocalX = std::max(minLocalX, float(bounds->x) * spriteScale - float(texture.dx) - pad);
        maxLocalX = std::min(maxLocalX, float(bounds->x + bounds->w) * spriteScale - float(texture.dx) + pad);
        minLocalZ = std::max(minLocalZ, top - float(bounds->y + bounds->h) * spriteScale - pad);
        maxLocalZ = std::min(maxLocalZ, top - float(bounds->y) * spriteScale + pad);
    }
    const auto left = anchor + right * minLocalX;
    const auto edge = anchor + right * maxLocalX;
    const Pointf minimum{std::min(left.x, edge.x), std::min(left.y, edge.y),
        std::min(left.z, edge.z) + minLocalZ};
    const Pointf maximum{std::max(left.x, edge.x), std::max(left.y, edge.y),
        std::max(left.z, edge.z) + maxLocalZ};
    if (!lighting.hasLightInBounds(minimum, maximum)) return;
    // Keep arms, sleeves, and weapons inside the lit mesh, skipping only fully transparent padding.
    actor_mesh_.build(
        {float(texture.w), float(texture.h)},
        {float(texture.dx) / spriteScale, top / spriteScale},
        cellSize / spriteScale,
        texture.alphaBounds());
    const auto& mesh = actor_mesh_;
    const auto size = mesh.local.size();
    if (size == 0) return;
    actor_destination_.resize(size);
    diffuse_.resize(size);
    scatter_.resize(size);
    if (nearClipCamera)
    {
        actor_world_.resize(size);
        actor_depths_.resize(size);
    }
    const float clipDepth = nearClipCamera ? (nearClipCamera->getNearPlane() + 1e-3f) : 0.0f;
    bool anyDiffuse{}, anyScatter{};
    bool anyInFront = !nearClipCamera;
    bool anyBehind{};
    for (std::size_t column = 0; column < mesh.stride; ++column)
    {
        const auto base = anchor + right * (mesh.local[column].x * spriteScale);
        lighting.prepareActorLightColumn(base.x, base.y, base.z + mesh.local.back().z * spriteScale,
            base.z + mesh.local.front().z * spriteScale, actor_light_column_);
        if (actor_light_column_.empty())
        {
            const Color dark{0, 0, 0, alpha};
            for (std::size_t i = column; i < size; i += mesh.stride)
            {
                const auto position = base + Pointf{0, 0, mesh.local[i].z * spriteScale};
                if (nearClipCamera)
                {
                    actor_world_[i] = position;
                    const float d = nearClipCamera->getDepth(position);
                    actor_depths_[i] = d;
                    if (d >= clipDepth)
                    {
                        anyInFront = true;
                        actor_destination_[i] = project(position);
                    }
                    else
                    {
                        anyBehind = true;
                    }
                }
                else
                {
                    actor_destination_[i] = project(position);
                }
                diffuse_[i] = dark;
                scatter_[i] = dark;
            }
            continue;
        }
        for (std::size_t i = column; i < size; i += mesh.stride)
        {
            const auto position = base + Pointf{0, 0, mesh.local[i].z * spriteScale};
            if (nearClipCamera)
            {
                actor_world_[i] = position;
                const float d = nearClipCamera->getDepth(position);
                actor_depths_[i] = d;
                if (d >= clipDepth)
                {
                    anyInFront = true;
                    actor_destination_[i] = project(position);
                }
                else
                {
                    anyBehind = true;
                }
            }
            else
            {
                actor_destination_[i] = project(position);
            }
            auto light = actor_light_column_.sample(position.z);
            light.diffuse.a = light.scatter.a = alpha;
            diffuse_[i] = light.diffuse;
            scatter_[i] = light.scatter;
            if (BattleSceneRenderMath::hasLightColor(light.diffuse)) anyDiffuse = true;
            if (BattleSceneRenderMath::hasLightColor(light.scatter)) anyScatter = true;
        }
    }
    if (!anyDiffuse || !anyInFront) return;

    std::span<const FPoint> drawDest = actor_destination_;
    std::span<const FPoint> baseSource = mesh.source;
    std::span<const Color> drawDiffuse = diffuse_;
    std::span<const Color> drawScatter = scatter_;
    std::span<const int> drawIndices = mesh.indices;

    if (nearClipCamera && anyBehind)
    {
        KysChess::clipLitMeshToNearPlane(
            actor_world_, actor_depths_, mesh.source, diffuse_, scatter_, mesh.indices,
            clipDepth, project,
            clipped_destination_, clipped_source_, clipped_diffuse_, clipped_scatter_, clipped_indices_);
        if (clipped_indices_.empty()) return;
        bool clippedHasDiffuse = false;
        bool clippedHasScatter = false;
        for (std::size_t i = 0; i < clipped_diffuse_.size(); ++i)
        {
            if (BattleSceneRenderMath::hasLightColor(clipped_diffuse_[i])) clippedHasDiffuse = true;
            if (BattleSceneRenderMath::hasLightColor(clipped_scatter_[i])) clippedHasScatter = true;
        }
        if (!clippedHasDiffuse) return;
        anyScatter = clippedHasScatter;
        drawDest = clipped_destination_;
        baseSource = clipped_source_;
        drawDiffuse = clipped_diffuse_;
        drawScatter = clipped_scatter_;
        drawIndices = clipped_indices_;
    }

    if (beforeDraw) beforeDraw();
    const auto offsetSource = [&](FPoint origin) -> std::span<const FPoint> {
        if (origin.x == 0.0f && origin.y == 0.0f) return baseSource;
        actor_source_.resize(baseSource.size());
        for (std::size_t i = 0; i < baseSource.size(); ++i)
            actor_source_[i] = {baseSource[i].x + origin.x, baseSource[i].y + origin.y};
        return actor_source_;
    };
    const int resolvedFrame = (frameIndex >= 0 && frameIndex < texture.count && texture.getTexture(frameIndex))
        ? frameIndex : 0;
    drawAdditiveTextureMesh(texture.getTexture(resolvedFrame), drawDest, offsetSource(texture.sourceOrigin(resolvedFrame)),
        drawDiffuse, drawIndices, lit_indices_);
    if (!anyScatter || texture.count > 1) return;
    texture.createWhiteTexture();
    if (auto* mask = texture.tex_white)
        drawAdditiveTextureMesh(mask, drawDest, offsetSource(texture.whiteSourceOrigin()),
            drawScatter, drawIndices, lit_indices_);
}

void BattleLightingRenderer::drawClassicActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, FPoint screenAnchor, std::uint8_t alpha, float spriteScale, int frameIndex)
{
    drawActor(texture, lighting, anchor, {1, 0, 0}, [=](Pointf point) -> FPoint {
        return {screenAnchor.x + point.x - anchor.x, screenAnchor.y - point.z + anchor.z};
    }, alpha, BattleSceneRenderMath::ClassicActorLightCellSize, {}, spriteScale, nullptr, frameIndex);
}

void BattleLightingRenderer::drawPaperActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const Camera& camera, std::uint8_t alpha,
    const std::function<void()>& beforeDraw)
{
    drawActor(texture, lighting, anchor, right, [&](Pointf point) -> FPoint {
        const auto screen = camera.project(point);
        return {screen.x, screen.y};
    }, alpha, BattleSceneRenderMath::PaperActorLightCellSize, beforeDraw, 1.0f, &camera);
}

namespace
{
void drawBattleVfxSpriteTexture(TextureWarpper* texture, Pointf clipScale, float clipAlpha, Pointf anchor, float scale,
    float angle, float reveal, float alpha)
{
    if (!texture || reveal <= 0 || alpha <= 0) return;
    texture->load();
    if (!texture->getTexture()) return;
    alpha *= clipAlpha;
    auto mesh = BattleSceneRenderMath::revealedDirectionalSprite(
        {anchor.x, anchor.y}, {float(texture->w), float(texture->h)},
        {float(texture->dx), float(texture->dy)},
        {scale * clipScale.x, scale * clipScale.y}, angle, reveal);
    const auto atlasOrigin = texture->sourceOrigin();
    if (atlasOrigin.x != 0.0f || atlasOrigin.y != 0.0f)
    {
        for (auto& uv : mesh.source)
        {
            uv.x += atlasOrigin.x;
            uv.y += atlasOrigin.y;
        }
    }
    constexpr std::array indices{0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    std::array<Color, 6> colors;
    const float opacityScale = 255 * std::clamp(alpha, 0.0f, 1.0f);
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = {255, 255, 255, static_cast<uint8_t>(mesh.opacity[i] * opacityScale)};
    Engine::getInstance()->renderTextureMesh(texture->getTexture(), mesh.positions, mesh.source, colors, indices);
}
}

TextureWarpper* battleCommonVfxTexture(BattleCommonVfx clip, int frame)
{
    const auto info = battleCommonVfxClip(clip);
    if (info.count <= 0) return nullptr;
    const int localFrame = frame < 0 ? 0 : frame % info.count;
    return TextureManager::getInstance()->getTexture(BattleCommonVfxGroup, info.start + localFrame);
}

void drawBattleVfxSprite(BattleCommonVfx clip, int frame, Pointf anchor, float scale,
    float angle, float reveal, float alpha)
{
    if (reveal <= 0 || alpha <= 0) return;
    const auto info = battleCommonVfxClip(clip);
    if (info.count <= 0) return;
    const int localFrame = std::clamp(frame, 0, info.count - 1);
    drawBattleVfxSpriteTexture(
        TextureManager::getInstance()->getTexture(BattleCommonVfxGroup, info.start + localFrame),
        info.scale, info.alpha, anchor, scale, angle, reveal, alpha);
}

void drawHealRisingPlusOverlay(Pointf anchor, float scale, int frame, int durationFrames, float alpha)
{
    if (alpha <= 0.0f || scale <= 0.0f || durationFrames <= 0) return;
    const float t = std::clamp(static_cast<float>(frame) / static_cast<float>(std::max(1, durationFrames - 1)), 0.0f, 1.0f);

    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(64);
    indices.reserve(96);

    auto pushQuad = [&](float x0, float y0, float x1, float y1, SDL_FColor c0, SDL_FColor c1) {
        const int base = static_cast<int>(vertices.size());
        vertices.push_back({{x0, y0}, c0, {}});
        vertices.push_back({{x1, y0}, c0, {}});
        vertices.push_back({{x1, y1}, c1, {}});
        vertices.push_back({{x0, y1}, c1, {}});
        indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };

    // 1. Soft bottom-to-top sweeping emerald energy band rising from feet (y = 0) up to head (y = -58 * scale).
    const float waveCenter = -6.0f - t * 52.0f;
    const float waveEnv = std::sin(t * 3.14159265f) * alpha;
    if (waveEnv > 0.01f)
    {
        const float halfW = 19.0f * scale;
        const float topY = anchor.y + (waveCenter - 12.0f) * scale;
        const float midY = anchor.y + waveCenter * scale;
        const float botY = anchor.y + std::min(0.0f, waveCenter + 14.0f) * scale;
        const SDL_FColor peak{0.42f, 0.96f, 0.58f, 0.36f * waveEnv};
        const SDL_FColor clear{0.42f, 0.96f, 0.58f, 0.0f};
        pushQuad(anchor.x - halfW, topY, anchor.x + halfW, midY, clear, peak);
        pushQuad(anchor.x - halfW, midY, anchor.x + halfW, botY, peak, clear);
    }

    // 2. Staggered glowing '+' healing crosses rising cleanly bottom-to-top from feet/waist to above shoulders.
    struct PlusSpec
    {
        float xOffset;
        float startY;
        float rise;
        float delay;
        float size;
    };
    constexpr std::array<PlusSpec, 4> pluses{{
        {-15.0f, -8.0f, 54.0f, 0.00f, 5.2f},
        { 14.0f, -5.0f, 52.0f, 0.14f, 4.8f},
        { -3.0f, -12.0f, 60.0f, 0.24f, 5.8f},
        { 19.0f, -10.0f, 48.0f, 0.36f, 4.2f},
    }};
    for (const auto& p : pluses)
    {
        const float localT = (t - p.delay) / std::max(0.15f, 1.0f - p.delay);
        if (localT <= 0.0f || localT >= 1.0f) continue;
        const float ease = 1.0f - (1.0f - localT) * (1.0f - localT);
        const float fadeIn = std::clamp(localT / 0.18f, 0.0f, 1.0f);
        const float fadeOut = std::clamp((1.0f - localT) / 0.30f, 0.0f, 1.0f);
        const float env = fadeIn * fadeOut * alpha;
        if (env <= 0.01f) continue;

        const float cx = anchor.x + p.xOffset * scale;
        const float cy = anchor.y + (p.startY - p.rise * ease) * scale;
        const float arm = p.size * scale;
        const float thick = std::max(1.6f, p.size * 0.34f * scale);
        const float haloPad = std::max(1.2f, p.size * 0.24f * scale);

        const SDL_FColor halo{0.24f, 0.88f, 0.46f, 0.58f * env};
        const SDL_FColor core{0.86f, 1.00f, 0.90f, 0.95f * env};
        // Outer emerald halo cross
        pushQuad(cx - arm - haloPad, cy - thick * 0.5f - haloPad, cx + arm + haloPad, cy + thick * 0.5f + haloPad, halo, halo);
        pushQuad(cx - thick * 0.5f - haloPad, cy - arm - haloPad, cx + thick * 0.5f + haloPad, cy + arm + haloPad, halo, halo);
        // Inner luminous mint-white '+' core
        pushQuad(cx - arm, cy - thick * 0.5f, cx + arm, cy + thick * 0.5f, core, core);
        pushQuad(cx - thick * 0.5f, cy - arm, cx + thick * 0.5f, cy + arm, core, core);
    }

    if (!indices.empty())
    {
        Engine::getInstance()->renderColoredMesh(vertices, indices);
    }
}

void drawBattleVfxSprites(std::span<const BattleVfxSprite> sprites, Pointf anchor, float scale)
{
    auto* group = TextureManager::getInstance()->getTextureGroup(BattleCommonVfxGroup);
    for (const auto& sprite : sprites)
    {
        const auto info = battleCommonVfxClip(sprite.clip);
        if (info.count <= 0) continue;
        // Skip the completely empty final baked frame on CueHeal (frame 15 has zero alpha).
        const int usableCount = sprite.clip == BattleCommonVfx::CueHeal && info.count > 1
            ? info.count - 1 : info.count;
        int localFrame = sprite.frame;
        if (sprite.durationFrames > 0)
            localFrame = std::min(localFrame * usableCount / sprite.durationFrames, usableCount - 1);
        if (localFrame >= 0 && localFrame < usableCount)
        {
            const int index = info.start + localFrame;
            if (index >= 0 && index < group->getTextureCount())
                drawBattleVfxSpriteTexture(group->group_[index], info.scale, info.alpha,
                    anchor + sprite.offset * scale, sprite.scale * scale, 0, 1, sprite.alpha);
        }
        if (sprite.clip == BattleCommonVfx::CueHeal)
        {
            drawHealRisingPlusOverlay(anchor, scale, sprite.frame, sprite.durationFrames, sprite.alpha);
        }
    }
}

void drawBattleWugongSprite(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, Pointf anchor, float scale, float angle, float reveal,
    float alpha, bool piercing)
{
    const auto& clip = battleWugongClip(profile, phase);
    if (phase == BattleVfxPhase::Strike)
    {
        if (frame >= BattleMeleeStrikeFrames) return;
        duration = BattleMeleeStrikeFrames;
    }
    if (clip.count <= 0 || duration <= 0) return;
    auto* group = TextureManager::getInstance()->getTextureGroup(battleVfxGroupPath(profile.id));
    const int localFrame = phase == BattleVfxPhase::Flight
        ? (frame < 0 ? 0 : frame % clip.count)
        : std::clamp(frame * clip.count / duration, 0, clip.count - 1);
    const int index = clip.start + localFrame;
    if (index < 0 || index >= group->getTextureCount()) return;
    const float contactScale = piercing && phase == BattleVfxPhase::Impact && !profile.signature ? .72f : 1.0f;
    drawBattleVfxSpriteTexture(group->group_[index], clip.scale, clip.alpha,
        anchor, scale * contactScale, angle, reveal, alpha);
}

void drawBattleProjectedVfx(std::span<const BattleVfxStroke> geometry,
    const std::function<std::optional<Pointf>(Pointf)>& project,
    std::pmr::memory_resource* frameMemory)
{
    std::pmr::vector<BattleVfxStroke> projected(frameMemory);
    projected.reserve(geometry.size());
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        const auto edge = project(stroke.from + Pointf{stroke.width, 0, 0});
        if (!from || !to || !edge) continue;
        projected.push_back({*from, *to, stroke.color, std::max(.7f, (*edge - *from).norm())});
    }
    drawBattleVfx(projected, {}, 1.0f, 0.0f, 1.0f, 1.0f, frameMemory);
}

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor, float scale,
    float angle, float lengthScale, float alpha, std::pmr::memory_resource* frameMemory)
{
    // Submit feathered colored quads in one draw call using the per-frame arena instead of static vectors.
    std::pmr::vector<SDL_Vertex> vertices(frameMemory);
    std::pmr::vector<int> indices(frameMemory);
    vertices.reserve(geometry.size() * 8);
    indices.reserve(geometry.size() * 18);
    const float cos = std::cos(angle), sin = std::sin(angle);
    const auto project = [&](Pointf p)
    {
        p.x *= lengthScale;
        return anchor + Pointf{(p.x * cos - p.y * sin) * scale, (p.x * sin + p.y * cos) * scale};
    };
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        auto normal = Pointf{from.y - to.y, to.x - from.x};
        const float lengthSquared = normal.x * normal.x + normal.y * normal.y;
        if (lengthSquared < 0.001f * 0.001f) continue;
        normal *= 1.0f / std::sqrt(lengthSquared);
        const float half = stroke.width * scale * .5f;
        const std::array offsets{-half - 1.4f, -half, half, half + 1.4f};
        const int base = static_cast<int>(vertices.size());
        for (int i = 0; i < 4; ++i)
        {
            const auto a = from + normal * offsets[i], b = to + normal * offsets[i];
            const SDL_FColor color{stroke.color.r / 255.0f, stroke.color.g / 255.0f,
                stroke.color.b / 255.0f, i == 0 || i == 3 ? 0.0f : stroke.color.a / 255.0f * alpha};
            vertices.push_back({{a.x, a.y}, color, {}});
            vertices.push_back({{b.x, b.y}, color, {}});
        }
        for (int i = 0; i < 3; ++i)
        {
            const int a = base + i * 2;
            indices.insert(indices.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
        }
    }
    Engine::getInstance()->renderColoredMesh(vertices, indices);
}
