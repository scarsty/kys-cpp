#include "BattleScenePaperRenderer.h"

#include "BattleMap.h"
#include "BattleSceneHud.h"
#include "BattleSceneRenderMath.h"
#include "TextureManager.h"
#include "battle/BattlePresentationVisuals.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numeric>
#include <utility>

namespace
{
constexpr int TILE_W = 36;
constexpr int COORD_COUNT = BATTLEMAP_COORD_COUNT;
constexpr float PAPER_CAMERA_CLASSIC_VIEW_ANGLE = -0.17453292520f;
constexpr float PAPER_FREE_CAMERA_ROTATE_SPEED = 2.1f;
constexpr float PAPER_FREE_CAMERA_HEIGHT_SPEED = 360.0f;
constexpr float PAPER_FREE_CAMERA_PAN_SPEED = 600.0f;
constexpr float PAPER_CAMERA_MIN_DISTANCE = 220.0f;
constexpr float PAPER_CAMERA_MAX_DISTANCE = 1200.0f;
constexpr float PAPER_CAMERA_ZOOM_SPEED = 1440.0f;
constexpr float PAPER_CAMERA_MOUSE_WHEEL_ZOOM_STEP = 80.0f;
constexpr float PAPER_CAMERA_MIN_HEIGHT = 80.0f;
constexpr float PAPER_CAMERA_MAX_HEIGHT = 520.0f;
constexpr float PAPER_AUTO_CENTER_DEAD_ZONE = 18.0f;
constexpr float PAPER_AUTO_CENTER_MAX_STEP = 16.0f;
constexpr float PAPER_GROUND_MESH_CENTER_RATIO = 0.64f;
constexpr int PAPER_GROUND_MESH_TARGET_DIVISIONS = 112;
constexpr int PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE = 8;
constexpr int PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE = 12;
constexpr float PAPER_GROUND_EDGE_FADE_TILE_COUNT = 16.0f;
constexpr float PAPER_GROUND_HORIZON_FADE_START_RATIO = 0.72f;
constexpr float PAPER_GROUND_HORIZON_FADE_END_RATIO = 1.35f;
constexpr float PAPER_GROUND_RADIAL_FADE_START_RATIO = 0.34f;
constexpr float PAPER_GROUND_RADIAL_FADE_END_RATIO = 0.48f;
constexpr uint8_t PAPER_GROUND_EDGE_MIN_ALPHA = 0;

float smoothStep(float edge0, float edge1, float value)
{
    if (edge1 <= edge0)
    {
        return value >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Pointf normalizeOr(Pointf value, Pointf fallback)
{
    if (value.norm() == 0)
    {
        value = fallback;
    }
    if (value.norm() != 0)
    {
        value.normTo(1);
    }
    return value;
}

void zoomPaperCameraKeepingPitch(float& distance, float& height, float targetDistance)
{
    assert(distance > 0.0f);
    const float heightPerDistance = height / distance;
    const float minDistance = std::max(PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MIN_HEIGHT / heightPerDistance);
    const float maxDistance = std::min(PAPER_CAMERA_MAX_DISTANCE, PAPER_CAMERA_MAX_HEIGHT / heightPerDistance);
    distance = std::clamp(targetDistance, minDistance, maxDistance);
    height = distance * heightPerDistance;
}

void projectVisibleGroundTiles(const Camera& camera, std::span<const Pointf> grid, int stride,
    std::vector<FPoint>& destination, std::vector<int>& indices, auto appendVertex)
{
    constexpr int TileCells = 8;
    destination.clear();
    indices.clear();
    const int columns = stride - 1;
    const int rows = static_cast<int>(grid.size()) / stride - 1;
    for (int y = 0; y < rows; y += TileCells)
        for (int x = 0; x < columns; x += TileCells)
        {
            const int right = std::min(x + TileCells, columns), bottom = std::min(y + TileCells, rows);
            if (!camera.groundRectMayBeVisible(grid[y * stride + x], grid[bottom * stride + right])) continue;

            const int base = static_cast<int>(destination.size());
            const int tileStride = right - x + 1;
            std::array<bool, (TileCells + 1) * (TileCells + 1)> inFront;
            int next{};
            for (int row = y; row <= bottom; ++row)
                for (int col = x; col <= right; ++col)
                {
                    const int vertex = row * stride + col;
                    const auto projected = camera.project(grid[vertex]);
                    inFront[next++] = projected.z > camera.getNearPlane();
                    destination.push_back({projected.x, projected.y});
                    appendVertex(vertex, projected.z);
                }

            for (int row = 0; row < bottom - y; ++row)
                for (int col = 0; col < right - x; ++col)
                {
                    const int a = row * tileStride + col;
                    const int b = a + 1, c = b + tileStride, d = a + tileStride;
                    if (inFront[a] && inFront[b] && inFront[c] && inFront[d])
                        indices.insert(indices.end(), {base + a, base + b, base + c, base + c, base + d, base + a});
                }
        }
}

TextureWarpper* tryLoadReadyTexture(TextureManager* textures, const std::string& groupName, int id, bool& stillLoading)
{
    const auto readiness = textures->prepareTexture(groupName, id, false);
    if (readiness == TextureManager::Availability::Loading)
    {
        stillLoading = true;
        return nullptr;
    }
    if (readiness == TextureManager::Availability::Failed)
    {
        return nullptr;
    }
    TextureWarpper* tex = textures->getTexture(groupName, id);
    if (!tex || !tex->hasImage)
    {
        return nullptr;
    }
    const auto tileReadiness = textures->prepareTexture(*tex, false);
    if (tileReadiness == TextureManager::Availability::Loading)
    {
        stillLoading = true;
        return nullptr;
    }
    if (tileReadiness == TextureManager::Availability::Ready)
    {
        tex->load();
    }
    return tex->getTexture() ? tex : nullptr;
}

std::optional<Pointf> defaultPaperCameraCenterFromRuntimeUnits(const BattleSceneUnitStore& units)
{
    double bestDistanceSquared = -1.0;
    Pointf selectedAlly;
    Pointf selectedEnemy;
    for (const auto& ally : units.runtimeUnits())
    {
        if (!ally.alive || ally.team != 0) continue;
        for (const auto& enemy : units.runtimeUnits())
        {
            if (!enemy.alive || enemy.team != 1) continue;
            const Pointf delta = enemy.motion.position - ally.motion.position;
            const double distanceSquared = delta.x * delta.x + delta.y * delta.y;
            if (bestDistanceSquared < 0.0 || distanceSquared < bestDistanceSquared)
            {
                bestDistanceSquared = distanceSquared;
                selectedAlly = ally.motion.position;
                selectedEnemy = enemy.motion.position;
            }
        }
    }

    if (bestDistanceSquared < 0.0)
    {
        return std::nullopt;
    }
    Pointf center = (selectedAlly + selectedEnemy) * 0.5;
    center.z = 0.0f;
    return BattleScenePaperRenderer::clampCameraCenter(center);
}
struct PaperGroundMetrics
{
    int earthBaseW{};
    int earthBaseH{};
    float originalW{};
    float originalH{};
    float textureW{};
    float textureH{};
    float sourceOffsetX{};
    float sourceOffsetY{};
    float minX{};
    float minY{};
    float maxX{};
    float maxY{};
    float edgeFadeDistance{};
    float horizonFadeStart{};
    float horizonFadeEnd{};
    float radialCenterX{};
    float radialCenterY{};
    float radialFadeStart{};
    float radialFadeEnd{};

    [[nodiscard]] float surfaceOpacity(float worldX, float worldY) const
    {
        const float clampedX = std::clamp(worldX + sourceOffsetX, 0.0f, textureW);
        const float clampedY = std::clamp(worldY + sourceOffsetY, 0.0f, textureH);
        const float distanceToEdge = std::min(
            std::min(clampedX, textureW - clampedX),
            std::min(clampedY, textureH - clampedY));
        const float edgeFade = smoothStep(0.0f, edgeFadeDistance, distanceToEdge);
        float alpha = PAPER_GROUND_EDGE_MIN_ALPHA + (255.0f - PAPER_GROUND_EDGE_MIN_ALPHA) * edgeFade;
        const float centerDx = clampedX - radialCenterX;
        const float centerDy = clampedY - radialCenterY;
        const float centerDistance = std::sqrt(centerDx * centerDx + centerDy * centerDy);
        const float radialFade = 1.0f - smoothStep(radialFadeStart, radialFadeEnd, centerDistance);
        alpha = std::min(alpha, 255.0f * radialFade);
        return std::clamp(alpha, 0.0f, 255.0f) / 255.0f;
    }
};

PaperGroundMetrics computePaperGroundMetrics(Texture* earth)
{
    PaperGroundMetrics m;
    if (earth)
    {
        Engine::getTextureSize(earth, m.earthBaseW, m.earthBaseH);
    }
    // earth_base is stored at 2:1 isometric scale; sample directly with V * 0.5 to avoid a 13824x13824 copy.
    m.originalW = static_cast<float>(COORD_COUNT * TILE_W * 2);
    m.originalH = static_cast<float>(COORD_COUNT * TILE_W * 2);
    m.textureW = static_cast<float>(std::max(1, m.earthBaseW > 0 ? m.earthBaseW : static_cast<int>(m.originalW)));
    m.textureH = static_cast<float>(std::max(1, m.earthBaseH > 0 ? m.earthBaseH * 2 : static_cast<int>(m.originalH)));
    m.sourceOffsetX = std::max(0.0f, (m.textureW - m.originalW) * 0.5f);
    m.sourceOffsetY = std::max(0.0f, (m.textureH - m.originalH) * 0.5f);
    m.minX = -m.sourceOffsetX;
    m.minY = -m.sourceOffsetY;
    m.maxX = m.textureW - m.sourceOffsetX;
    m.maxY = m.textureH - m.sourceOffsetY;
    m.edgeFadeDistance = static_cast<float>(TILE_W) * PAPER_GROUND_EDGE_FADE_TILE_COUNT;
    m.horizonFadeStart = std::max(m.edgeFadeDistance, m.originalW * PAPER_GROUND_HORIZON_FADE_START_RATIO);
    m.horizonFadeEnd = std::max(m.horizonFadeStart + m.edgeFadeDistance, m.originalW * PAPER_GROUND_HORIZON_FADE_END_RATIO);
    m.radialCenterX = m.textureW * 0.5f;
    m.radialCenterY = m.textureH * 0.5f;
    const float radialBase = std::min(m.textureW, m.textureH);
    m.radialFadeStart = radialBase * PAPER_GROUND_RADIAL_FADE_START_RATIO;
    m.radialFadeEnd = radialBase * PAPER_GROUND_RADIAL_FADE_END_RATIO;
    return m;
}
}    // namespace

void BattleScenePaperRenderer::resetSky()
{
    paper_sky_.reset();
    paper_building_center_.reset();
    paper_sky_.generateClouds();
}

void BattleScenePaperRenderer::invalidateGroundCache()
{
    paper_ground_grid_.positions.clear();
    paper_ground_grid_.uv.clear();
    paper_ground_grid_.alpha.clear();
    paper_ground_grid_.receivers.clear();
    paper_ground_grid_.indices.clear();
    paper_fog_grid_.clear();
    paper_fog_alpha_.clear();
    paper_fog_stride_ = 0;
    wall_projection_.reset();
    paper_ground_projection_.reset();
    paper_ground_layer_ready_ = false;
}

void BattleScenePaperRenderer::resetTouch()
{
    paper_camera_touch_.reset();
}

void BattleScenePaperRenderer::onViewActivated()
{
    // Keep a stable near-top-down direction so switching from 2D does not rotate to the enemy formation.
    last_control_ticks_ = SDL_GetTicks();
    paper_camera_angle_ = PAPER_CAMERA_CLASSIC_VIEW_ANGLE;
    paper_camera_distance_ = std::clamp(paper_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    paper_camera_height_ = std::clamp(paper_camera_height_, PAPER_CAMERA_MIN_HEIGHT, PAPER_CAMERA_MAX_HEIGHT);
}

Pointf BattleScenePaperRenderer::clampCameraCenter(Pointf center)
{
    const float groundExtent = static_cast<float>(COORD_COUNT * TILE_W * 2);
    return BattleSceneRenderMath::clampPaperCameraCenter(center, groundExtent, groundExtent);
}

void BattleScenePaperRenderer::updateAutoCenter(Pointf& cameraPos, const BattleSceneUnitStore& units, bool snap) const
{
    const auto center = defaultPaperCameraCenterFromRuntimeUnits(units);
    if (!center)
    {
        return;
    }
    if (snap)
    {
        cameraPos = *center;
        return;
    }

    Pointf delta = *center - cameraPos;
    delta.z = 0.0f;
    const float distance = delta.norm();
    if (distance <= PAPER_AUTO_CENTER_DEAD_ZONE)
    {
        return;
    }
    const float step = std::min(PAPER_AUTO_CENTER_MAX_STEP, distance - PAPER_AUTO_CENTER_DEAD_ZONE);
    delta.normTo(step);
    cameraPos = clampCameraCenter(cameraPos + delta);
}

void BattleScenePaperRenderer::handleKeyboardControls(Pointf& cameraPos, bool& cameraAutoCenter)
{
    auto* engine = Engine::getInstance();
    const auto now = SDL_GetTicks();
    const float dt = static_cast<float>(std::min<Uint64>(now - last_control_ticks_, 50)) / 1000.0f;
    last_control_ticks_ = now;
    float targetDistance = paper_camera_distance_;
    if (engine->checkKeyPress(K_Z))
    {
        targetDistance += PAPER_CAMERA_ZOOM_SPEED * dt;
    }
    if (engine->checkKeyPress(K_X))
    {
        targetDistance -= PAPER_CAMERA_ZOOM_SPEED * dt;
    }
    zoomPaperCameraKeepingPitch(paper_camera_distance_, paper_camera_height_, targetDistance);

    float cameraRotate = 0.0f;
    float cameraHeightDelta = 0.0f;
    if (engine->checkKeyPress(K_LEFT)) cameraRotate += 1.0f;
    if (engine->checkKeyPress(K_RIGHT)) cameraRotate -= 1.0f;
    if (engine->checkKeyPress(K_UP)) cameraHeightDelta -= 1.0f;
    if (engine->checkKeyPress(K_DOWN)) cameraHeightDelta += 1.0f;

    Pointf cameraPan = paperKeyboardPanVector(
        paper_camera_angle_,
        engine->checkKeyPress(K_W),
        engine->checkKeyPress(K_S),
        engine->checkKeyPress(K_A),
        engine->checkKeyPress(K_D));
    if (cameraPan.norm() != 0)
    {
        cameraAutoCenter = false;
        cameraPan.normTo(PAPER_FREE_CAMERA_PAN_SPEED * dt);
        cameraPos = clampCameraCenter(cameraPos + cameraPan);
    }
    paper_camera_angle_ += cameraRotate * PAPER_FREE_CAMERA_ROTATE_SPEED * dt;
    paper_camera_height_ = std::clamp(
        paper_camera_height_ + cameraHeightDelta * PAPER_FREE_CAMERA_HEIGHT_SPEED * dt,
        PAPER_CAMERA_MIN_HEIGHT,
        PAPER_CAMERA_MAX_HEIGHT);
}

void BattleScenePaperRenderer::handleOrbitDrag(float deltaX, float deltaY, int uiW, int uiH)
{
    paper_camera_angle_ += paperDragRotationDelta(deltaX, static_cast<float>(uiW));
    paper_camera_height_ = std::clamp(
        paper_camera_height_ + paperDragHeightDelta(
            deltaY,
            static_cast<float>(uiH),
            PAPER_CAMERA_MIN_HEIGHT,
            PAPER_CAMERA_MAX_HEIGHT),
        PAPER_CAMERA_MIN_HEIGHT,
        PAPER_CAMERA_MAX_HEIGHT);
}

void BattleScenePaperRenderer::handleMouseWheel(float wheelY)
{
    zoomPaperCameraKeepingPitch(
        paper_camera_distance_,
        paper_camera_height_,
        paper_camera_distance_ - wheelY * PAPER_CAMERA_MOUSE_WHEEL_ZOOM_STEP);
}

void BattleScenePaperRenderer::handleTouchSample(
    const TouchSample& sample,
    const BattleControlLayout& controls,
    int uiW,
    int uiH,
    Pointf& cameraPos,
    bool& cameraAutoCenter,
    const TouchCallbacks& callbacks)
{
    for (const auto& action : paper_camera_touch_.process(sample, controls))
    {
        switch (action.type)
        {
        case PaperCameraTouchActionType::Tap:
            callbacks.onTap(action.delta);
            break;
        case PaperCameraTouchActionType::ControlActivated:
            callbacks.onControlActivated(action.control, action.pressPosition, sample.uiPosition);
            break;
        case PaperCameraTouchActionType::PanActivated:
            cameraAutoCenter = false;
            break;
        case PaperCameraTouchActionType::Pan:
            cameraPos = clampCameraCenter(cameraPos + paperTouchPanDelta(
                paper_camera_angle_,
                paper_camera_distance_,
                paper_camera_height_,
                PaperSky::CameraFov,
                static_cast<float>(uiH),
                action.delta.x,
                action.delta.y));
            break;
        case PaperCameraTouchActionType::Pair:
            if (action.previousSpan > 0.001f && action.currentSpan > 0.001f)
            {
                zoomPaperCameraKeepingPitch(
                    paper_camera_distance_,
                    paper_camera_height_,
                    paperTouchPinchDistance(paper_camera_distance_, action.previousSpan, action.currentSpan));
            }
            handleOrbitDrag(action.delta.x, action.delta.y, uiW, uiH);
            break;
        }
    }
}

void BattleScenePaperRenderer::drawPaperFog(const Context& ctx, const Camera& camera)
{
    const auto& fog = ctx.common.fog();
    const bool showFog = ctx.common.fogOfWarActive();
    const bool hasGroundLight = fog.hasLightInBounds({0, 0, .5f}, {fog.extent(), fog.extent(), .5f}, true);
    if (!showFog && !hasGroundLight) return;
    auto* earth = Engine::getInstance()->getTexture("earth_base");
    const float extent = fog.extent();
    if (paper_fog_grid_.empty())
    {
        // Match the actual extended Paper ground bounds and radial/edge opacity so fog never
        // darkens the sky beyond the faded terrain perimeter or under texture-size clamps.
        constexpr int divisions = 64;
        constexpr int extDivs = 6;
        const auto metrics = computePaperGroundMetrics(earth);
        auto buildAxis = [&](float minVal, float maxVal) {
            std::vector<float> coords;
            coords.reserve(divisions + extDivs * 2 + 1);
            if (minVal < -0.5f)
            {
                for (int i = 0; i < extDivs; ++i)
                    coords.push_back(minVal + (0.0f - minVal) * (static_cast<float>(i) / extDivs));
            }
            for (int i = 0; i <= divisions; ++i)
                coords.push_back(extent * (static_cast<float>(i) / divisions));
            if (maxVal > extent + 0.5f)
            {
                for (int i = 1; i <= extDivs; ++i)
                    coords.push_back(extent + (maxVal - extent) * (static_cast<float>(i) / extDivs));
            }
            return coords;
        };
        const auto xs = buildAxis(metrics.minX, metrics.maxX);
        const auto ys = buildAxis(metrics.minY, metrics.maxY);
        paper_fog_stride_ = static_cast<int>(xs.size());
        paper_fog_horizon_start_ = metrics.horizonFadeStart;
        paper_fog_horizon_end_ = metrics.horizonFadeEnd;
        paper_fog_grid_.reserve(xs.size() * ys.size());
        paper_fog_alpha_.reserve(xs.size() * ys.size());
        for (float wy : ys)
        {
            for (float wx : xs)
            {
                paper_fog_grid_.push_back({wx, wy, .5f});
                paper_fog_alpha_.push_back(metrics.surfaceOpacity(wx, wy));
            }
        }
    }
    auto& uv = paper_mesh_uv_;
    auto& world = paper_fog_visible_vertices_;
    uv.clear();
    world.clear();
    auto& vertices = paper_mesh_batch_.vertices;
    vertices.clear();
    const float size = static_cast<float>(fog.textureSize());
    const float invExtent = 1.0f / std::max(1.0f, extent);
    projectVisibleGroundTiles(camera, paper_fog_grid_, paper_fog_stride_, paper_mesh_destination_, paper_mesh_indices_,
        [&](int index, float depth) {
            const Pointf& pos = paper_fog_grid_[index];
            if (showFog)
            {
                const float horizonFade = smoothStep(paper_fog_horizon_start_, paper_fog_horizon_end_, depth);
                const float opacity = std::min(paper_fog_alpha_[index], 1.0f - horizonFade);
                const float uNorm = std::clamp(pos.x * invExtent, 0.0f, 1.0f);
                const float vNorm = std::clamp(pos.y * invExtent, 0.0f, 1.0f);
                vertices.push_back({paper_mesh_destination_.back(), {1, 1, 1, opacity},
                    {(.5f + uNorm * (size - 1.0f)) / size, (.5f + vNorm * (size - 1.0f)) / size}});
            }
            if (hasGroundLight) world.push_back(pos);
        });
    if (showFog)
    {
        Engine::getInstance()->renderTexturedGeometry(ctx.common.fogTexture(), vertices, paper_mesh_indices_);
        vertices.clear();
    }
    if (!hasGroundLight || !earth) return;
    int width{}, height{};
    Engine::getTextureSize(earth, width, height);
    const float offsetX = std::max(0.0f, (width - extent) * .5f);
    const float offsetY = std::max(0.0f, (height - extent * .5f) * .5f);
    uv.resize(world.size());
    for (size_t i = 0; i < world.size(); ++i)
        uv[i] = { std::clamp(world[i].x + offsetX, 0.0f, static_cast<float>(width)),
            std::clamp(world[i].y * .5f + offsetY, 0.0f, static_cast<float>(height)) };
    ctx.lightingRenderer.drawSurface(earth, fog, world, paper_mesh_destination_, uv, paper_mesh_indices_, true);
}

void BattleScenePaperRenderer::drawPaperGround(const Context& ctx, const Camera& camera, Texture* texture)
{
    auto* renderer = Engine::getInstance()->getRenderer();
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    Engine::setColor(texture, {255, 255, 255, 255});
    if (!paper_ground_projection_ || !camera.sameProjection(*paper_ground_projection_))
    {
        // Draw only the current frame's mesh while the camera moves; build the ground cache once the view settles.
        paper_ground_projection_ = camera;
        paper_ground_layer_ready_ = false;
        renderPaperGroundMesh(camera, texture);
        return;
    }
    if (!paper_ground_layer_ready_)
    {
        if (!paper_ground_layer_)
        {
            paper_ground_layer_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                SDL_TEXTUREACCESS_TARGET, ctx.renderCenterX * 2, ctx.renderCenterY * 2));
            if (!paper_ground_layer_ || !SDL_SetTextureBlendMode(paper_ground_layer_.get(), SDL_BLENDMODE_BLEND)
                || !SDL_SetTextureScaleMode(paper_ground_layer_.get(), SDL_SCALEMODE_NEAREST))
            {
                paper_ground_layer_.reset();
                renderPaperGroundMesh(camera, texture);
                return;
            }
        }
        auto* target = SDL_GetRenderTarget(renderer);
        if (!SDL_SetRenderTarget(renderer, paper_ground_layer_.get()))
        {
            renderPaperGroundMesh(camera, texture);
            return;
        }
        Color drawColor;
        SDL_GetRenderDrawColor(renderer, &drawColor.r, &drawColor.g, &drawColor.b, &drawColor.a);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, drawColor.r, drawColor.g, drawColor.b, drawColor.a);

        // Store unblended ground RGBA and composite it over this frame's sky and clouds when blitting to the scene.
        SDL_BlendMode previousBlend;
        SDL_GetTextureBlendMode(texture, &previousBlend);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
        renderPaperGroundMesh(camera, texture);
        SDL_SetTextureBlendMode(texture, previousBlend);
        SDL_SetRenderTarget(renderer, target);
        paper_ground_layer_ready_ = true;
    }
    SDL_RenderTexture(renderer, paper_ground_layer_.get(), nullptr, nullptr);
}

void BattleScenePaperRenderer::drawPaperGroundAnimations(const Context& ctx, const Camera& camera, double timeSeconds)
{
    const auto& plan = ctx.battleMap.biomeKitPlan();
    if (plan.groundAnimations.empty()) return;

    constexpr float extent = static_cast<float>(TILE_W);
    KysChess::BiomeKitSpriteRef previous;
    Texture* rawTexture = nullptr;
    std::array<FPoint, 4> source{};
    for (const auto& tile : plan.groundAnimations)
    {
        if (tile.sprite != previous)
        {
            previous = tile.sprite;
            rawTexture = nullptr;
            if (auto* tex = BattleSceneMapState::resolveBiomeKitTexture(tile.sprite))
            {
                const int frame = TextureManager::cyclicFrameIndex(*tex, timeSeconds);
                rawTexture = tex->getTexture(frame);
                const auto rect = tex->sourceRect(frame);
                const float left = static_cast<float>(rect.x);
                const float top = static_cast<float>(rect.y);
                const float right = left + rect.w;
                const float bottom = top + rect.h;
                source = {FPoint{left, top}, FPoint{right, top}, FPoint{right, bottom}, FPoint{left, bottom}};
            }
        }
        if (!rawTexture) continue;

        const auto p = ctx.battleMap.pos45To90(tile.cell.x, tile.cell.y);
        const std::array world{
            Pointf{p.x - extent, p.y - extent, 0.0f}, Pointf{p.x + extent, p.y - extent, 0.0f},
            Pointf{p.x + extent, p.y + extent, 0.0f}, Pointf{p.x - extent, p.y + extent, 0.0f},
        };
        renderPaperProjectedPlane(ctx.lightingRenderer, camera, rawTexture, world, source, 2, 2, {255, 255, 255, 255});
    }
    flushPaperMeshBatch();
}

void BattleScenePaperRenderer::renderPaperGroundMesh(const Camera& camera, Texture* texture)
{
    auto& grid = paper_ground_grid_;
    if (grid.positions.empty())
    {
        const auto metrics = computePaperGroundMetrics(texture);

        auto makeGroundMeshLines = [](float minValue, float maxValue, float originalSize)
        {
            std::vector<float> lines;
            lines.reserve(PAPER_GROUND_MESH_TARGET_DIVISIONS + PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE * 2 + 8);
            auto addLine = [&](float value)
            {
                lines.push_back(std::clamp(value, minValue, maxValue));
            };
            auto addSegment = [&](float start, float end, int divisions)
            {
                if (start > maxValue || end < minValue) return;
                start = std::clamp(start, minValue, maxValue);
                end = std::clamp(end, minValue, maxValue);
                if (end < start) return;
                divisions = std::max(1, divisions);
                for (int i = 0; i <= divisions; ++i)
                {
                    const float factor = static_cast<float>(i) / divisions;
                    addLine(start + (end - start) * factor);
                }
            };

            const float centerMargin = originalSize * (1.0f - PAPER_GROUND_MESH_CENTER_RATIO) * 0.5f;
            const float originalMin = 0.0f;
            const float originalMax = originalSize;
            const float centerMin = originalMin + centerMargin;
            const float centerMax = originalMax - centerMargin;
            const int centerDivisions = std::max(16,
                PAPER_GROUND_MESH_TARGET_DIVISIONS
                - PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE * 2
                - PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE * 2);

            addSegment(minValue, originalMin, PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE);
            addSegment(originalMin, centerMin, PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE);
            addSegment(centerMin, centerMax, centerDivisions);
            addSegment(centerMax, originalMax, PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE);
            addSegment(originalMax, maxValue, PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE);

            std::sort(lines.begin(), lines.end());
            std::vector<float> uniqueLines;
            uniqueLines.reserve(lines.size());
            for (float value : lines)
            {
                if (uniqueLines.empty() || std::abs(value - uniqueLines.back()) > 0.25f)
                {
                    uniqueLines.push_back(value);
                }
            }
            if (uniqueLines.size() < 2)
            {
                uniqueLines = { minValue, maxValue };
            }
            return uniqueLines;
        };

        const auto meshXLines = makeGroundMeshLines(metrics.minX, metrics.maxX, metrics.originalW);
        const auto meshYLines = makeGroundMeshLines(metrics.minY, metrics.maxY, metrics.originalH);
        grid.stride = static_cast<int>(meshXLines.size());
        grid.horizonFadeStart = metrics.horizonFadeStart;
        grid.horizonFadeEnd = metrics.horizonFadeEnd;

        const auto vertexCount = meshXLines.size() * meshYLines.size();
        grid.positions.reserve(vertexCount);
        grid.uv.reserve(vertexCount);
        grid.alpha.reserve(vertexCount);

        const float invEarthW = 1.0f / std::max(1.0f, static_cast<float>(metrics.earthBaseW));
        const float invEarthH = 1.0f / std::max(1.0f, static_cast<float>(metrics.earthBaseH));
        for (float sourceY : meshYLines)
        {
            for (float sourceX : meshXLines)
            {
                const float clampedSourceX = std::clamp(sourceX + metrics.sourceOffsetX, 0.0f, metrics.textureW);
                const float clampedSourceY = std::clamp(sourceY + metrics.sourceOffsetY, 0.0f, metrics.textureH);
                grid.positions.push_back({sourceX, sourceY, 0});
                grid.uv.push_back({clampedSourceX * invEarthW, clampedSourceY * 0.5f * invEarthH});
                grid.alpha.push_back(metrics.surfaceOpacity(sourceX, sourceY));
            }
        }
    }
    auto& vertices = paper_mesh_batch_.vertices;
    vertices.clear();
    grid.receivers.clear();
    projectVisibleGroundTiles(camera, grid.positions, grid.stride, paper_mesh_destination_, grid.indices,
        [&](int index, float depth) {
            const float fade = smoothStep(grid.horizonFadeStart, grid.horizonFadeEnd, depth);
            const float a = std::min(grid.alpha[index], 1.0f - fade);
            grid.receivers.push_back({paper_mesh_destination_.back(), grid.positions[index], a});
            vertices.push_back({paper_mesh_destination_.back(), {1.0f, 1.0f, 1.0f, a}, grid.uv[index]});
        });
    Engine::getInstance()->renderTexturedGeometry(texture, vertices, grid.indices);
    vertices.clear();
}

void BattleScenePaperRenderer::bindPaperMeshTexture(Texture* texture)
{
    if (paper_mesh_batch_.texture == texture) return;
    flushPaperMeshBatch();
    float tw = 1.0f, th = 1.0f;
    SDL_GetTextureSize(texture, &tw, &th);
    paper_mesh_batch_.texture = texture;
    paper_mesh_batch_.invTexW = 1.0f / std::max(1.0f, tw);
    paper_mesh_batch_.invTexH = 1.0f / std::max(1.0f, th);
}

void BattleScenePaperRenderer::flushPaperMeshBatch()
{
    if (!paper_mesh_batch_.indices.empty())
    {
        Engine::getInstance()->renderTexturedGeometry(
            paper_mesh_batch_.texture, paper_mesh_batch_.vertices, paper_mesh_batch_.indices);
        paper_mesh_batch_.vertices.clear();
        paper_mesh_batch_.indices.clear();
    }
    paper_mesh_batch_.texture = nullptr;
}

bool BattleScenePaperRenderer::renderPaperProjectedPlane(
    BattleLightingRenderer& lightingRenderer,
    const Camera& camera,
    Texture* texture,
    std::span<const Pointf> world,
    std::span<const FPoint> source,
    int columns,
    int rows,
    Color color,
    const BattleFogOfWar* lighting,
    bool capturePlaneForOverlay,
    const BattleSceneRenderMath::CaveCurve* curve)
{
    if (!texture || world.size() != 4 || source.size() != 4)
    {
        return false;
    }

    const float clipDepth = camera.getNearPlane() + 1e-3f;
    if (curve)
    {
        columns = BattleSceneRenderMath::CaveCurve::steps;
        if (!curve->side) rows = columns;
    }
    auto bend = [curve](Pointf p, float u, float v) {
        return curve ? p + curve->offset(u, v) : p;
    };
    const float margin = curve ? BattleSceneRenderMath::CaveCurve::maxShift : 0.f;
    float minDepth = 1e9f, maxDepth = -1e9f;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const float depth = camera.getDepth(world[i]);
        minDepth = std::min(minDepth, depth);
        maxDepth = std::max(maxDepth, depth);
    }
    if (maxDepth + margin < clipDepth)
    {
        return false;
    }

    std::array<FPoint, 4> cornerProj{};
    if (minDepth - margin >= clipDepth)
    {
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        auto include = [&](Pointf point) {
            const auto p = camera.project(point);
            minX = std::min(minX, p.x);
            maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
            return FPoint{p.x, p.y};
        };
        for (std::size_t i = 0; i < 4; ++i)
        {
            cornerProj[i] = include(world[i]);
            // The falloff never exceeds the corner's bilinear weight.
            if (curve && (curve->shift[i].x || curve->shift[i].y))
                include(world[i] + Pointf{curve->shift[i].x, curve->shift[i].y, 0});
        }
        if (maxX < 0.0f || minX > camera.viewportWidth() || maxY < 0.0f || minY > camera.viewportHeight())
        {
            return false;
        }
    }

    bool needsSurfaceLight = false;
    if (lighting && lighting->hasLights())
    {
        Pointf minW = world[0], maxW = world[0];
        for (std::size_t i = 1; i < 4; ++i)
        {
            minW.x = std::min(minW.x, world[i].x);
            minW.y = std::min(minW.y, world[i].y);
            minW.z = std::min(minW.z, world[i].z);
            maxW.x = std::max(maxW.x, world[i].x);
            maxW.y = std::max(maxW.y, world[i].y);
            maxW.z = std::max(maxW.z, world[i].z);
        }
        const Pointf pad{margin, margin, 0};
        needsSurfaceLight = lighting->hasLightInBounds(minW - pad, maxW + pad, false);
    }

    columns = std::clamp(columns, 1, 32);
    rows = std::clamp(rows, 1, 32);
    bindPaperMeshTexture(texture);
    auto& batch = paper_mesh_batch_;
    const float invTexW = batch.invTexW;
    const float invTexH = batch.invTexH;
    const SDL_FColor fcolor{
        color.r / 255.0f,
        color.g / 255.0f,
        color.b / 255.0f,
        color.a / 255.0f,
    };

    if (minDepth - margin < clipDepth)
    {
        const int subCols = std::max(columns, 2);
        const int subRows = std::max(rows, 2);
        const float invCols = 1.0f / static_cast<float>(subCols);
        const float invRows = 1.0f / static_cast<float>(subRows);
        const float viewW = camera.viewportWidth();
        const float viewH = camera.viewportHeight();

        if (needsSurfaceLight) paper_plane_world_.clear();
        if (needsSurfaceLight || capturePlaneForOverlay)
        {
            paper_plane_destination_.clear();
            paper_plane_source_.clear();
            paper_plane_indices_.clear();
            paper_plane_grid_size_ = { 0, 0 };
        }

        auto evalVertex = [&](int col, int row) -> KysChess::PaperClipVertex {
            const float s = static_cast<float>(col) * invCols;
            const float t = static_cast<float>(row) * invRows;
            const Pointf top = world[0] + (world[1] - world[0]) * s;
            const Pointf bot = world[3] + (world[2] - world[3]) * s;
            const Pointf wp = bend(top + (bot - top) * t, s, t);
            const float uTop = source[0].x + (source[1].x - source[0].x) * s;
            const float uBot = source[3].x + (source[2].x - source[3].x) * s;
            const float vTop = source[0].y + (source[1].y - source[0].y) * s;
            const float vBot = source[3].y + (source[2].y - source[3].y) * s;
            return { wp, uTop + (uBot - uTop) * t, vTop + (vBot - vTop) * t, camera.getDepth(wp) };
        };

        bool anyEmitted = false;
        std::array<KysChess::PaperClipVertex, 6> clipped{};
        std::array<FPoint, 6> screen{};
        for (int row = 0; row < subRows; ++row)
        {
            for (int col = 0; col < subCols; ++col)
            {
                const std::array<KysChess::PaperClipVertex, 4> subQuad{
                    evalVertex(col, row),
                    evalVertex(col + 1, row),
                    evalVertex(col + 1, row + 1),
                    evalVertex(col, row + 1),
                };
                const std::size_t outCount = KysChess::clipQuadToNearPlane(subQuad, clipDepth, clipped);
                if (outCount == 0) continue;
                float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
                for (std::size_t k = 0; k < outCount; ++k)
                {
                    const auto p = camera.project(clipped[k].world);
                    screen[k] = { p.x, p.y };
                    minX = std::min(minX, p.x);
                    maxX = std::max(maxX, p.x);
                    minY = std::min(minY, p.y);
                    maxY = std::max(maxY, p.y);
                }
                if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH) continue;
                const int batchBase = static_cast<int>(batch.vertices.size());
                const int planeBase = static_cast<int>(paper_plane_destination_.size());
                for (std::size_t k = 0; k < outCount; ++k)
                {
                    batch.vertices.push_back({
                        screen[k], fcolor, { clipped[k].u * invTexW, clipped[k].v * invTexH }
                    });
                    if (needsSurfaceLight) paper_plane_world_.push_back(clipped[k].world);
                    if (needsSurfaceLight || capturePlaneForOverlay)
                    {
                        paper_plane_destination_.push_back(screen[k]);
                        paper_plane_source_.push_back({ clipped[k].u, clipped[k].v });
                    }
                }
                for (std::size_t k = 1; k + 1 < outCount; ++k)
                {
                    batch.indices.push_back(batchBase);
                    batch.indices.push_back(batchBase + static_cast<int>(k));
                    batch.indices.push_back(batchBase + static_cast<int>(k + 1));
                    if (needsSurfaceLight || capturePlaneForOverlay)
                    {
                        paper_plane_indices_.push_back(planeBase);
                        paper_plane_indices_.push_back(planeBase + static_cast<int>(k));
                        paper_plane_indices_.push_back(planeBase + static_cast<int>(k + 1));
                    }
                }
                anyEmitted = true;
            }
        }
        if (anyEmitted && needsSurfaceLight)
        {
            flushPaperMeshBatch();
            lightingRenderer.drawSurface(texture, *lighting, paper_plane_world_,
                paper_plane_destination_, paper_plane_source_, paper_plane_indices_, false, color.a);
        }
        return anyEmitted;
    }

    const int baseVertex = static_cast<int>(batch.vertices.size());

    if (!needsSurfaceLight && !capturePlaneForOverlay)
    {
        if (columns == 1 && rows == 1)
        {
            batch.vertices.push_back({cornerProj[0], fcolor, {source[0].x * invTexW, source[0].y * invTexH}});
            batch.vertices.push_back({cornerProj[1], fcolor, {source[1].x * invTexW, source[1].y * invTexH}});
            batch.vertices.push_back({cornerProj[2], fcolor, {source[2].x * invTexW, source[2].y * invTexH}});
            batch.vertices.push_back({cornerProj[3], fcolor, {source[3].x * invTexW, source[3].y * invTexH}});
            batch.indices.insert(batch.indices.end(), {
                baseVertex, baseVertex + 1, baseVertex + 2,
                baseVertex + 2, baseVertex + 3, baseVertex,
            });
            return true;
        }

        const float invCols = 1.0f / columns;
        const float invRows = 1.0f / rows;
        for (int row = 0; row <= rows; ++row)
        {
            const float v = row * invRows;
            const Pointf rowLeft = world[0] + (world[3] - world[0]) * v;
            const Pointf rowRight = world[1] + (world[2] - world[1]) * v;
            const Pointf rowStep = (rowRight - rowLeft) * invCols;
            const FPoint srcLeft{
                source[0].x + (source[3].x - source[0].x) * v,
                source[0].y + (source[3].y - source[0].y) * v,
            };
            const FPoint srcRight{
                source[1].x + (source[2].x - source[1].x) * v,
                source[1].y + (source[2].y - source[1].y) * v,
            };
            const FPoint srcStep{ (srcRight.x - srcLeft.x) * invCols, (srcRight.y - srcLeft.y) * invCols };
            for (int column = 0; column <= columns; ++column)
            {
                const auto projected = camera.project(bend(rowLeft + rowStep * static_cast<float>(column), column * invCols, v));
                batch.vertices.push_back({
                    {projected.x, projected.y},
                    fcolor,
                    {(srcLeft.x + srcStep.x * column) * invTexW, (srcLeft.y + srcStep.y * column) * invTexH},
                });
            }
        }
        const int stride = columns + 1;
        for (int row = 0; row < rows; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                const int topLeft = baseVertex + row * stride + column;
                const int topRight = topLeft + 1;
                const int bottomLeft = topLeft + stride;
                const int bottomRight = bottomLeft + 1;
                batch.indices.insert(batch.indices.end(), {
                    topLeft, topRight, bottomRight,
                    bottomRight, bottomLeft, topLeft,
                });
            }
        }
        return true;
    }

    const std::size_t vertexCount = static_cast<std::size_t>(columns + 1) * (rows + 1);
    if (needsSurfaceLight) paper_plane_world_.resize(vertexCount);
    paper_plane_destination_.resize(vertexCount);
    paper_plane_source_.resize(vertexCount);

    const float invCols = 1.0f / columns;
    const float invRows = 1.0f / rows;
    std::size_t next = 0;
    for (int row = 0; row <= rows; ++row)
    {
        const float v = row * invRows;
        const Pointf rowLeft = world[0] + (world[3] - world[0]) * v;
        const Pointf rowRight = world[1] + (world[2] - world[1]) * v;
        const Pointf rowStep = (rowRight - rowLeft) * invCols;
        const FPoint srcLeft{
            source[0].x + (source[3].x - source[0].x) * v,
            source[0].y + (source[3].y - source[0].y) * v,
        };
        const FPoint srcRight{
            source[1].x + (source[2].x - source[1].x) * v,
            source[1].y + (source[2].y - source[1].y) * v,
        };
        const FPoint srcStep{ (srcRight.x - srcLeft.x) * invCols, (srcRight.y - srcLeft.y) * invCols };
        for (int column = 0; column <= columns; ++column)
        {
            const Pointf position = bend(rowLeft + rowStep * static_cast<float>(column), column * invCols, v);
            if (needsSurfaceLight) paper_plane_world_[next] = position;
            const auto projected = camera.project(position);
            const FPoint dst{ projected.x, projected.y };
            const FPoint uv{ srcLeft.x + srcStep.x * column, srcLeft.y + srcStep.y * column };
            paper_plane_destination_[next] = dst;
            paper_plane_source_[next] = uv;
            batch.vertices.push_back({dst, fcolor, {uv.x * invTexW, uv.y * invTexH}});
            ++next;
        }
    }

    const std::array gridSize{columns, rows};
    if (paper_plane_grid_size_ != gridSize)
    {
        paper_plane_indices_.resize(static_cast<std::size_t>(columns) * rows * 6);
        BattleSceneRenderMath::writeGridIndices(columns, rows, paper_plane_indices_);
        paper_plane_grid_size_ = gridSize;
    }
    for (const int idx : paper_plane_indices_)
    {
        batch.indices.push_back(baseVertex + idx);
    }

    if (needsSurfaceLight)
    {
        flushPaperMeshBatch();
        lightingRenderer.drawSurface(texture, *lighting, paper_plane_world_,
            paper_plane_destination_, paper_plane_source_, paper_plane_indices_, false, color.a);
    }
    return true;
}

void BattleScenePaperRenderer::updatePaperBuildings(const Context& ctx, Point cameraCell)
{
    const auto& sun = ctx.atmosphere.sunLight();
    const auto sunKey = sun.directionKey();
    if (paper_building_center_ && paper_building_center_->x == cameraCell.x && paper_building_center_->y == cameraCell.y
        && paper_building_sun_key_ == sunKey)
    {
        return;
    }
    paper_building_center_ = cameraCell;
    paper_building_sun_key_ = sunKey;
    wall_projection_.reset();
    paper_static_sprites_.clear();

    const auto& kitPlan = ctx.battleMap.biomeKitPlan();

    const int buildingMargin = 8;
    auto kitCellAt = [&](int x, int y) -> const KysChess::BiomeKitCellLayers*
    {
        if (ctx.battleMap.isOutLine(x, y)) return nullptr;
        return &kitPlan.at(x, y);
    };
    auto wallHeightAt = [&](int x, int y) -> float
    {
        return BattleSceneRenderMath::paperCellWallHeight(kitCellAt(x, y));
    };

    auto* textures = TextureManager::getInstance();
    bool anyWallLoading = false;
    auto loadKitSprite = [&](KysChess::BiomeKitSpriteRef ref) -> TextureWarpper*
    {
        if (!ref.valid()) return nullptr;
        return tryLoadReadyTexture(
            textures, KysChess::biomeKitTextureGroup(ref.pack), ref.spriteId, anyWallLoading);
    };
    auto* beacon = kitPlan.mountedLights.empty() ? nullptr : loadKitSprite(kitPlan.mountedLightSprite);
    auto addWallEdge = [&](const Pointf& a, const Pointf& b, Texture* texture, float neighborHeight,
        float wallHeight, BattleSceneRenderMath::CaveCurve curve, Rect src)
    {
        const auto slice = BattleSceneRenderMath::computePaperWallEdgeSlice(neighborHeight, wallHeight, 1.0f);
        const float x = float(src.x), y = float(src.y);
        const float sampleH = src.h * slice.uvBottomY;
        PaperSprite sprite;
        sprite.texture = texture;
        sprite.source = {
            FPoint{x, y}, FPoint{x + src.w, y},
            FPoint{x + src.w, y + sampleH}, FPoint{x, y + sampleH},
        };
        sprite.world = {
            Pointf{ a.x, a.y, slice.topZ },
            Pointf{ b.x, b.y, slice.topZ },
            Pointf{ b.x, b.y, slice.bottomZ },
            Pointf{ a.x, a.y, slice.bottomZ },
        };
        sprite.hasQuad = true;
        sprite.color = BattleSceneRenderMath::paperWallFaceTint(a, b, sun.direction());
        sprite.curve = curve;
        sprite.sortAnchor = { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, slice.sortZ };
        sprite.usePerspectiveMesh = true;
        paper_static_sprites_.push_back(sprite);
    };
    auto addWallTopCap = [&](const Pointf& p00, const Pointf& p10, const Pointf& p11, const Pointf& p01,
        TextureWarpper* tex, float wallHeight)
    {
        if (!tex) return;
        const auto origin = tex->sourceOrigin();
        PaperSprite sprite;
        sprite.texture = tex->getTexture();
        sprite.source = {
            FPoint{ origin.x, origin.y },
            FPoint{ origin.x + static_cast<float>(tex->w), origin.y },
            FPoint{ origin.x + static_cast<float>(tex->w), origin.y + static_cast<float>(tex->h) },
            FPoint{ origin.x, origin.y + static_cast<float>(tex->h) },
        };
        sprite.world = {
            Pointf{ p00.x, p00.y, wallHeight },
            Pointf{ p10.x, p10.y, wallHeight },
            Pointf{ p11.x, p11.y, wallHeight },
            Pointf{ p01.x, p01.y, wallHeight },
        };
        sprite.hasQuad = true;
        sprite.sortAnchor = {
            (p00.x + p10.x + p11.x + p01.x) * 0.25f,
            (p00.y + p10.y + p11.y + p01.y) * 0.25f,
            wallHeight
        };
        sprite.usePerspectiveMesh = true;
        paper_static_sprites_.push_back(sprite);
    };

    for (int sum = -ctx.viewSumRegion - buildingMargin; sum <= ctx.viewSumRegion + 15 + buildingMargin; ++sum)
    {
        for (int i = -ctx.viewWidthRegion - buildingMargin; i <= ctx.viewWidthRegion + buildingMargin; ++i)
        {
            const int ix = cameraCell.x + i + (sum / 2);
            const int iy = cameraCell.y - i + (sum - sum / 2);
            if (ctx.battleMap.isOutLine(ix, iy)) continue;
            const auto& kitCell = kitPlan.at(ix, iy);
            if (kitCell.paperRail.valid())
            {
                if (auto* tex = loadKitSprite(kitCell.paperRail))
                {
                    const auto center = ctx.battleMap.pos45To90(ix, iy);
                    const Pointf halfSpan{ TILE_W * 0.5f, TILE_W * 0.5f, 0.0f };
                    const Pointf height{ 0.0f, 0.0f, KysChess::RiversideKitSprite::kPaperRailHeight };
                    const auto origin = tex->sourceOrigin();
                    const float right = origin.x + tex->w;
                    const float bottom = origin.y + tex->h;
                    PaperSprite sprite;
                    sprite.texture = tex->getTexture();
                    sprite.world = { center - halfSpan + height, center + halfSpan + height,
                        center + halfSpan, center - halfSpan };
                    sprite.source = { origin, FPoint{right, origin.y}, FPoint{right, bottom}, FPoint{origin.x, bottom} };
                    sprite.sortAnchor = center + height * 0.5f;
                    sprite.color = BattleSceneRenderMath::paperWallFaceTint(center - halfSpan, center + halfSpan, sun.direction());
                    sprite.hasQuad = true;
                    sprite.usePerspectiveMesh = true;
                    paper_static_sprites_.push_back(sprite);
                }
                continue;
            }
            const float wallHeight = BattleSceneRenderMath::paperCellWallHeight(&kitCell);
            if (wallHeight > 0.0f)
            {
                const auto firstFace = paper_static_sprites_.size();
                Pointf p00{}, p10{}, p11{}, p01{};
                if (BattleSceneRenderMath::isBiomeKitCaveRock(kitCell))
                {
                    const auto corners = BattleSceneRenderMath::paperCaveCellCorners(
                        ix, iy, COORD_COUNT, static_cast<float>(TILE_W));
                    p00 = corners[0];
                    p10 = corners[1];
                    p11 = corners[2];
                    p01 = corners[3];
                }
                else
                {
                    p00 = ctx.battleMap.pos45To90(ix, iy);
                    p10 = ctx.battleMap.pos45To90(ix + 1, iy);
                    p01 = ctx.battleMap.pos45To90(ix, iy + 1);
                    p11 = ctx.battleMap.pos45To90(ix + 1, iy + 1);
                }
                auto* sideTex = loadKitSprite(kitCell.paperWallSide);
                const bool basalt = BattleSceneRenderMath::usesSanctumBasalt(kitCell);
                auto* capTex = loadKitSprite(kitCell.paperWallCap.valid() ? kitCell.paperWallCap : kitCell.paperWallSide);
                const auto curve = BattleSceneRenderMath::isBiomeKitCaveRock(kitCell)
                    ? BattleSceneRenderMath::CaveCurve::cap(kitPlan, ix, iy) : BattleSceneRenderMath::CaveCurve{};
                auto side = [&](int edge, Pointf a, Pointf b, float neighborHeight) {
                    if (!sideTex || neighborHeight >= wallHeight) return;
                    auto src = sideTex->sourceRect();
                    if (basalt) src = BattleSceneRenderMath::basaltFace(src, {ix, iy}, edge);
                    addWallEdge(a, b, sideTex->getTexture(), neighborHeight, wallHeight, curve.edge(edge), src);
                };
                side(0, p00, p10, wallHeightAt(ix, iy - 1));
                const auto east = paper_static_sprites_.size();
                side(1, p10, p11, wallHeightAt(ix + 1, iy));
                const auto south = paper_static_sprites_.size();
                side(2, p11, p01, wallHeightAt(ix, iy + 1));
                side(3, p01, p00, wallHeightAt(ix - 1, iy));
                const auto endSides = paper_static_sprites_.size();
                addWallTopCap(p00, p10, p11, p01, capTex, wallHeight);
                if (BattleSceneRenderMath::isBiomeKitCaveRock(kitCell))
                    for (auto i = firstFace; i < paper_static_sprites_.size(); ++i)
                    {
                        auto& face = paper_static_sprites_[i];
                        face.caveRock = true;
                        if (i == endSides) face.curve = curve;
                        if (!basalt || !face.curve.side) face.color = ctx.atmosphere.caveRockLight(face.color);
                        if (!face.curve.side) face.color = KysChess::BattleAtmosphere::caveCapLight(face.color);
                        // Order cave faces and standing billboards by their ground footprints.
                        face.sortAnchor.z = 0;
                    }
                if (sideTex && kitCell.caveLightEdge)
                {
                    const auto light = ctx.atmosphere.caveWallLight(ix, iy, kitCell, beacon);
                    if (light.texture)
                    {
                        // Keep the wall's exact vertices, depth and sightline fade for all its layers.
                        const auto support = light.edge == 1 ? east : south;
                        auto overlay = paper_static_sprites_[support];
                        overlay.wallLight = PaperSprite::WallLight{support, light.mount};
                        overlay.color = {255, 255, 255, 255};
                        auto layer = [&](Texture* texture, Rect src) {
                            overlay.texture = texture;
                            const float x = float(src.x), y = float(src.y);
                            overlay.source = {FPoint{x, y}, FPoint{x + src.w, y}, FPoint{x + src.w, y + src.h}, FPoint{x, y + src.h}};
                            paper_static_sprites_.push_back(overlay);
                        };
                        layer(light.texture, light.source);
                        if (light.ornament)
                        {
                            // The center of a three-face run is straight even beside rounded corners.
                            assert(!overlay.curve.curved);
                            overlay.wallLight->ornament = true;
                            const auto axis = overlay.world[1] - overlay.world[0];
                            const float half = light.ornamentSize * .5f;
                            const auto tangent = axis * (half / float(axis.norm()));
                            const auto mid = overlay.sortAnchor + Pointf{0, 0, wallHeight * KysChess::CaveArt::mountHeight};
                            const Pointf up{0, 0, half};
                            overlay.world = {mid - tangent + up, mid + tangent + up, mid + tangent - up, mid - tangent - up};
                            layer(light.ornament, light.crop);
                        }
                    }
                }
                if (auto* overlayTex = loadKitSprite(kitCell.paperWallEastOverlay))
                {
                    const Pointf edgeDir = p11 - p10;
                    const Pointf outward{ 0.70710678f, 0.70710678f, 0.0f };
                    const Pointf leftPt = p10 - edgeDir * 0.75f + outward * 1.5f;
                    const Pointf rightPt = p10 + edgeDir * 0.75f + outward * 1.5f;
                    const float bottomZ = wallHeight * 0.42f;
                    const float topZ = wallHeight * 0.80f;
                    const auto origin = overlayTex->sourceOrigin();
                    PaperSprite overlay;
                    overlay.texture = overlayTex->getTexture();
                    overlay.source = {
                        origin, FPoint{ origin.x + overlayTex->w, origin.y },
                        FPoint{ origin.x + overlayTex->w, origin.y + overlayTex->h }, FPoint{ origin.x, origin.y + overlayTex->h },
                    };
                    overlay.world = {
                        Pointf{ leftPt.x, leftPt.y, topZ }, Pointf{ rightPt.x, rightPt.y, topZ },
                        Pointf{ rightPt.x, rightPt.y, bottomZ }, Pointf{ leftPt.x, leftPt.y, bottomZ },
                    };
                    overlay.hasQuad = true;
                    overlay.color = BattleSceneRenderMath::paperWallFaceTint(p10, p11, sun.direction());
                    overlay.sortAnchor = (leftPt + rightPt) * 0.5f + outward + Pointf{ 0.0f, 0.0f, (bottomZ + topZ) * 0.5f };
                    overlay.usePerspectiveMesh = true;
                    paper_static_sprites_.push_back(overlay);
                }
                if (auto* capPropTex = loadKitSprite(kitCell.paperWallCapProp))
                {
                    const Pointf capCenter{ (p00.x + p10.x + p11.x + p01.x) * 0.25f, (p00.y + p10.y + p11.y + p01.y) * 0.25f, wallHeight };
                    PaperSprite finial;
                    finial.tex = capPropTex;
                    finial.spriteScale = KysChess::kBiomeKitSpriteScale;
                    finial.anchor = capCenter;
                    finial.sortAnchor = capCenter + Pointf{ 0.0f, 0.0f, 2.0f };
                    finial.usePerspectiveMesh = true;
                    paper_static_sprites_.push_back(finial);
                }
                continue;
            }
            if (!kitCell.foregroundPrimary.valid()) continue;
            if (auto* tex = loadKitSprite(kitCell.foregroundPrimary))
            {
                auto anchor = ctx.battleMap.pos45To90(ix, iy);
                PaperSprite sprite;
                sprite.selfLit = ctx.atmosphere.selfLit(kitCell.foregroundPrimary);
                // Stand fixtures at the cell center, clear of the adjacent wall box.
                if (sprite.selfLit) anchor.y += TILE_W;
                sprite.tex = tex;
                sprite.spriteScale = KysChess::kBiomeKitSpriteScale;
                sprite.anchor = anchor;
                // Standing lamps next to a gate sort at the middle of the glass, as wall
                // faces sort at mid-height. Sorting on the floor slices them with the cap.
                sprite.sortAnchor = anchor + (sprite.selfLit ? Pointf{0, 0, 44} : Pointf{0, 18, 0});
                sprite.usePerspectiveMesh = true;
                sprite.animationPhase = ix * 3 + iy * 5;
                sprite.silhouetteOpacity = ctx.atmosphere.silhouetteOpacity(kitCell.foregroundPrimary);
                paper_static_sprites_.push_back(sprite);
            }
        }
    }
    if (beacon)
    {
        for (const auto& light : kitPlan.mountedLights)
        {
            if (!BattleSceneRenderMath::inBuildingRegion(light.cell, cameraCell, ctx.viewWidthRegion + buildingMargin,
                -ctx.viewSumRegion - buildingMargin, ctx.viewSumRegion + 15 + buildingMargin)) continue;
            const auto& support = kitPlan.at(light.cell.x, light.cell.y);
            if (support.caveLightEdge) continue;
            const auto p = ctx.battleMap.pos45To90(light.cell.x, light.cell.y) + KysChess::BattleAtmosphere::beaconAnchor(
                support, light.spill, KysChess::BattleShadowLayout::Paper25D);
            PaperSprite lamp;
            lamp.tex = beacon;
            lamp.spriteScale = KysChess::kBiomeKitSpriteScale;
            lamp.anchor = p - Pointf{0, 0, KysChess::kClassicTileCenterOffsetPx};
            lamp.sortAnchor = p;
            lamp.usePerspectiveMesh = true;
            lamp.selfLit = true;
            if (support.paperRail.valid()) lamp.sortAnchor.z *= .5f;
            else if (p.z == 0) lamp.sortAnchor.z = support.paperWallHeight * .5f;
            lamp.sortAnchor.z += .5f;
            paper_static_sprites_.push_back(lamp);
        }
    }
    if (anyWallLoading)
    {
        // Re-evaluate wall textures on a later frame once transient Loading completes.
        paper_building_center_.reset();
    }
}

void BattleScenePaperRenderer::draw(const Context& ctx, std::pmr::memory_resource* frameMemory)
{
    auto* engine = Engine::getInstance();
    const int sceneW = ctx.renderCenterX * 2;
    const int sceneH = ctx.renderCenterY * 2;

    if (ctx.cameraAutoCenter && !ctx.battlePaused)
    {
        updateAutoCenter(ctx.cameraPos, ctx.sceneUnits, false);
    }

    // The opaque Paper background can go straight to the main canvas when the final blit is an identity.
    // Keep the scene texture for different canvas sizes, weather tinting, and visible refraction.
    auto* scene = engine->getTexture("scene");
    auto* main = engine->getMainTexture();
    Uint8 red, green, blue, alpha;
    SDL_GetTextureColorMod(scene, &red, &green, &blue);
    SDL_GetTextureAlphaMod(scene, &alpha);
    const bool direct = main->w == sceneW && main->h == sceneH
        && red == 255 && green == 255 && blue == 255 && alpha == 255
        && std::ranges::none_of(ctx.airTearing.waves(), [](const auto& wave) { return wave.ageFrames > 0; });
    engine->setRenderTarget(direct ? main : scene);

    Pointf cameraCenter = { ctx.cameraPos.x, ctx.cameraPos.y, 0.0f };
    paper_camera_distance_ = std::clamp(paper_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    paper_camera_height_ = std::clamp(paper_camera_height_, PAPER_CAMERA_MIN_HEIGHT, PAPER_CAMERA_MAX_HEIGHT);
    Pointf cameraPosition = {
        ctx.cameraPos.x + std::cos(paper_camera_angle_) * paper_camera_distance_,
        ctx.cameraPos.y + std::sin(paper_camera_angle_) * paper_camera_distance_,
        paper_camera_height_
    };

    if (ctx.cameraShakeUpdatesRemaining > 0)
    {
        Pointf viewDir = cameraCenter - cameraPosition;
        viewDir.z = 0;
        viewDir = normalizeOr(viewDir, { 0, 1, 0 });
        const Pointf paperRight = normalizeOr({ viewDir.y, -viewDir.x, 0 }, { 1, 0, 0 });
        const Pointf shakeOffset = paperRight * static_cast<float>(ctx.jitterX * 2)
            + viewDir * static_cast<float>(ctx.jitterY * 2);
        cameraCenter += shakeOffset;
        cameraPosition += shakeOffset;
    }

    const Camera camera(cameraPosition, cameraCenter, float(sceneW), float(sceneH), PaperSky::CameraFov, 8.0f);
    paper_sky_.render(engine, camera, cameraCenter - cameraPosition, ctx.atmosphere.preset());

    Pointf viewDir = cameraCenter - cameraPosition;
    viewDir.z = 0;
    viewDir = normalizeOr(viewDir, { 0, 1, 0 });
    const Pointf paperRight = camera.right();
    const Pointf cameraForward = normalizeOr(cameraCenter - cameraPosition, { 0, 1, 0 });
    const Pointf cameraUp = normalizeOr(
        {
            paperRight.y * cameraForward.z - paperRight.z * cameraForward.y,
            paperRight.z * cameraForward.x - paperRight.x * cameraForward.z,
            paperRight.x * cameraForward.y - paperRight.y * cameraForward.x,
        },
        { 0, 0, 1 });

    if (auto* earth = engine->getTexture("earth_base")) drawPaperGround(ctx, camera, earth);

    const double atmosphereTimeSec = static_cast<double>(SDL_GetTicks()) * 0.001;
    const double animTimeSec = static_cast<double>(engine->presentedTicks()) * 0.001;
    drawPaperGroundAnimations(ctx, camera, animTimeSec);
    const auto cameraCell = ctx.battleMap.pos90To45(ctx.cameraPos.x, ctx.cameraPos.y);
    updatePaperBuildings(ctx, cameraCell);

    std::pmr::vector<BattlePreparedActorSprite> preparedActors(frameMemory);
    ctx.common.prepareActorSprites(
        preparedActors,
        ctx.sceneUnits,
        ctx.hurtFlashTimers,
        ctx.isFormationPreview,
        ctx.battleEnded,
        viewDir,
        paperRight);

    paper_shadow_casters_.clear();
    auto appendPaperCaster = [&](TextureWarpper* tex, Pointf anchor, float scale, float opacity,
        std::optional<int> phase, float contactRadius, float contactOpacity, bool clampRootToGround) {
        if (!tex || opacity <= 0.0f) return;
        tex->load();
        const int frameIdx = phase
            ? TextureManager::cyclicFrameIndex(*tex, animTimeSec, *phase)
            : 0;
        auto* rawTex = tex->getTexture(frameIdx);
        if (!rawTex) return;
        const Rect frame{0, 0, tex->w, tex->h};
        const auto bounds = BattleSceneRenderMath::paperSilhouetteBounds(frame, tex->alphaBounds(),
            clampRootToGround ? &tex->shadowFootprint(frameIdx) : nullptr);
        const Rect crop = bounds.value_or(frame);
        const float contentW = crop.w * scale, contentH = crop.h * scale;
        const float left = crop.x * scale - tex->dx;
        const float top = BattleSceneRenderMath::groundedSilhouetteTop(float(tex->dy), scale, bounds) - crop.y * scale;
        paper_shadow_casters_.push_back({
            .texture = rawTex,
            .srcRect = tex->sourceCrop(crop, frameIdx),
            .anchor = anchor,
            .paperRight = paperRight,
            .left = left,
            .right = left + contentW,
            .top = top,
            .bottom = top - contentH,
            .opacity = opacity,
            .contactRadius = contactRadius,
            .contentW = contentW,
            .contentH = contentH,
            .contactOpacity = contactOpacity,
            .clampRootToGround = clampRootToGround,
        });
    };
    for (const auto& sprite : paper_static_sprites_)
    {
        if (sprite.silhouetteOpacity == 0 || !sprite.tex) continue;
        appendPaperCaster(
            sprite.tex,
            sprite.anchor,
            sprite.spriteScale,
            sprite.silhouetteOpacity * sprite.alpha / 255.0f,
            sprite.animationPhase, 0.0f, 0.0f, true);
    }
    for (const auto& actor : preparedActors)
    {
        if (!actor.castsShadow) continue;
        const float altScale = std::max(0.55f, 1.0f - actor.position.z / 160.0f);
        const float altAlpha = std::max(0.35f, 1.0f - actor.position.z / 140.0f);
        appendPaperCaster(actor.tex, actor.position, 1.0f, 1.0f, std::nullopt,
            15.0f * altScale, 0.22f * altAlpha, false);
    }
    ctx.atmosphere.updateCastShadows(
        ctx.battleMap.biomeKitPlan(), cameraCell, ctx.viewWidthRegion + 8, ctx.viewSumRegion + 8,
        {}, 0, KysChess::BattleShadowLayout::Paper25D);
    ctx.atmosphere.drawPaperGroundLighting(
        engine, camera, sceneW, sceneH, atmosphereTimeSec,
        paper_ground_grid_.receivers, paper_ground_grid_.indices, paper_shadow_casters_);

    for (const auto& area : ctx.areaEffects.areas)
    {
        auto* texture = battleCommonVfxTexture(battleAreaCommonVfx(area.style),
            std::max(0, ctx.areaEffects.frame - area.createdFrame));
        if (!texture) continue;
        texture->load();
        auto* rawTexture = texture->getTexture();
        if (!rawTexture) continue;
        const float radius = static_cast<float>(area.radiusTiles * area.tileWidth);
        constexpr float GroundOffset = 1.25f;
        const std::array<Pointf, 4> world{
            Pointf{ area.center.x - radius, area.center.y - radius, GroundOffset },
            Pointf{ area.center.x + radius, area.center.y - radius, GroundOffset },
            Pointf{ area.center.x + radius, area.center.y + radius, GroundOffset },
            Pointf{ area.center.x - radius, area.center.y + radius, GroundOffset },
        };
        const auto origin = texture->sourceOrigin();
        const std::array<FPoint, 4> source{
            FPoint{ origin.x, origin.y },
            FPoint{ origin.x + static_cast<float>(texture->w), origin.y },
            FPoint{ origin.x + static_cast<float>(texture->w), origin.y + static_cast<float>(texture->h) },
            FPoint{ origin.x, origin.y + static_cast<float>(texture->h) },
        };
        renderPaperProjectedPlane(ctx.lightingRenderer, camera, rawTexture, world, source, 4, 4,
            {255, 255, 255, KysChess::Battle::battleAreaVisualAlpha(area, ctx.areaEffects.frame)});
    }
    flushPaperMeshBatch();

    drawPaperFog(ctx, camera);
    ctx.common.drawGroundSlams(
        ctx.sceneUnits,
        ctx.attackEffects,
        ctx.groundSlams,
        ctx.isFormationPreview,
        [&](Pointf p) -> std::optional<Pointf> {
            const auto point = camera.project(p);
            if (point.z <= camera.getNearPlane()) return {};
            return Pointf{point.x, point.y};
        },
        frameMemory);

    auto& sprites = paper_sprites_;
    sprites = paper_static_sprites_;
    using RuntimeUnit = KysChess::Battle::BattleRuntimeUnit;
    struct PaperRoleBarAnchor
    {
        const RuntimeUnit* unit{};
        Pointf head;
        Pointf torso;
        Pointf spriteHead;
    };
    std::pmr::vector<PaperRoleBarAnchor> roleBarAnchors(frameMemory);
    roleBarAnchors.reserve(preparedActors.size());

    for (const auto& actor : preparedActors)
    {
        const auto& unit = *actor.unit;
        PaperSprite sprite;
        sprite.tex = actor.tex;
        sprite.anchor = actor.position;
        sprite.sortAnchor = actor.sortPosition;
        sprite.isRoleSprite = true;
        sprite.unitId = actor.castsShadow ? unit.id : -1;
        sprite.alpha = 255;
        sprite.color = actor.color;
        sprite.white = actor.white;
        if (actor.castsShadow)
        {
            const float height = BattleSceneRenderMath::paperRoleInfoAnchorZ(actor.tex->dy, actor.tex->alphaBounds());
            roleBarAnchors.push_back({&unit, actor.position + Pointf{0, 0, actor.roleInfoAnchorZ},
                actor.position + Pointf{0, 0, height * 0.55f}, actor.position + Pointf{0, 0, height * 0.94f}});
        }
        else
        {
            sprite.rot = actor.faceTowards >= 2 ? 90 : 270;
            sprite.turn = 0;
        }
        sprites.push_back(sprite);
    }

    for (const auto& echo : ctx.roleEchoEffects)
    {
        const auto render = BattleSceneRenderCommon::roleEchoRenderState(ctx.sceneUnits, echo);
        if (!render || !ctx.common.unitVisibleInFog(ctx.sceneUnits, echo.SourceUnitId, ctx.isFormationPreview)) continue;
        const auto& presentation = ctx.sceneUnits.requirePresentation(echo.SourceUnitId);
        auto echoFacing = presentation.paperFacing;
        const int faceTowards = echoFacing.update(render->facing, viewDir, paperRight, echo.ActType, echo.Frame);
        auto* tex = BattleSceneRenderCommon::fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                echo.ActType,
                echo.Frame));
        if (!tex) continue;
        tex->load();
        if (!tex->getTexture()) continue;

        PaperSprite sprite;
        sprite.tex = tex;
        sprite.anchor = render->position;
        sprite.sortAnchor = render->position;
        sprite.alpha = static_cast<uint8_t>(std::clamp(battleRoleEchoRenderAlpha(echo), 0, 255));
        sprite.color = battleRoleEchoTint();
        sprites.push_back(sprite);
    }

    for (const auto& effect : ctx.attackEffects)
    {
        if (battleAttackUsesDirectionalSprite(effect) || !effect.CommonVfx) continue;
        const int frame = effect.TotalEffectFrame > 0 ? effect.Frame % effect.TotalEffectFrame : 0;
        auto* tex = battleCommonVfxTexture(*effect.CommonVfx, frame);
        if (!tex) continue;
        Pointf effectPosition = effect.Pos;
        if (effect.FollowUnitId >= 0)
        {
            effectPosition = ctx.sceneUnits.requireRuntimeUnit(effect.FollowUnitId).motion.position + effect.Pos;
        }
        for (const auto& sample : battleAttackSpriteSamples(effect, effectPosition, frameMemory))
        {
            if (!ctx.common.effectVisibleInFog(ctx.sceneUnits, effect, sample.position, ctx.isFormationPreview)) continue;
            PaperSprite sprite;
            sprite.tex = tex;
            sprite.anchor = sample.position;
            sprite.sortAnchor = sample.position;
            sprite.faceCamera = true;
            sprite.color = effect.Tint;
            sprite.alpha = sample.alpha;
            sprites.push_back(sprite);
        }
    }

    for (auto& sprite : sprites)
    {
        sprite.sortDepth = camera.getDepth(sprite.sortAnchor);
        if (sprite.wallLight)
            sprite.color.a = sprites[sprite.wallLight->support].color.a;
        else if (sprite.caveRock)
        {
            auto distance = [&](Pointf target) {
                return BattleSceneRenderMath::caveSightlineDistance(sprite.world, sprite.curve, cameraPosition, target);
            };
            for (const auto& actor : roleBarAnchors)
            {
                if (!actor.unit->alive) continue;
                const float cover = smoothStep(-12, 4, std::max(distance(actor.torso), distance(actor.spriteHead)));
                sprite.color.a = std::min(sprite.color.a, static_cast<uint8_t>(255 - 168 * cover));
            }
        }
    }
    paper_sprite_order_.resize(sprites.size());
    std::iota(paper_sprite_order_.begin(), paper_sprite_order_.end(), std::size_t{0});
    std::ranges::sort(paper_sprite_order_, [&](std::size_t a, std::size_t b) {
        const auto& lhs = sprites[a];
        const auto& rhs = sprites[b];
        if (lhs.sortDepth != rhs.sortDepth) return lhs.sortDepth > rhs.sortDepth;
        if (lhs.turn != rhs.turn) return lhs.turn < rhs.turn;
        return a < b;
    });

    const auto& fog = ctx.common.fog();
    const bool cacheWalls = !fog.hasLights() && wall_projection_ && camera.sameProjection(*wall_projection_);
    if (!cacheWalls)
    {
        wall_planes_.clear();
        wall_vertices_.clear();
        wall_indices_.clear();
        if (fog.hasLights()) wall_projection_.reset();
        else wall_projection_ = camera;
    }
    else
        wall_planes_.resize(paper_static_sprites_.size());

    auto renderPaperTexture = [&](const PaperSprite& sprite, std::size_t index)
    {
        if (sprite.texture && sprite.hasQuad)
        {
            const int divisions = sprite.usePerspectiveMesh ? 2 : 1;
            auto drawPlane = [&] {
                const bool receivesLight = sprite.usePerspectiveMesh && sprite.receivesLocalLight();
                renderPaperProjectedPlane(ctx.lightingRenderer, camera, sprite.texture, sprite.world, sprite.source,
                    divisions, divisions, sprite.color, receivesLight ? &fog : nullptr, false,
                    sprite.curve.curved ? &sprite.curve : nullptr);
            };
            if (!cacheWalls || index >= wall_planes_.size())
            {
                drawPlane();
                return;
            }
            auto& plane = wall_planes_[index];
            auto& batch = paper_mesh_batch_;
            if (plane.ready && plane.indexBegin == plane.indexEnd) return;
            bindPaperMeshTexture(sprite.texture);
            const int base = static_cast<int>(batch.vertices.size());
            if (!plane.ready)
            {
                const auto firstIndex = batch.indices.size();
                drawPlane();
                plane.vertexBegin = static_cast<int>(wall_vertices_.size());
                wall_vertices_.insert(wall_vertices_.end(), batch.vertices.begin() + base, batch.vertices.end());
                plane.vertexEnd = static_cast<int>(wall_vertices_.size());
                plane.indexBegin = static_cast<int>(wall_indices_.size());
                for (auto i = firstIndex; i < batch.indices.size(); ++i)
                    wall_indices_.push_back(batch.indices[i] - base);
                plane.indexEnd = static_cast<int>(wall_indices_.size());
                plane.ready = true;
                return;
            }
            batch.vertices.insert(batch.vertices.end(), wall_vertices_.begin() + plane.vertexBegin,
                wall_vertices_.begin() + plane.vertexEnd);
            // Sight can change while the camera is stationary.
            const auto c = sprite.color;
            for (auto i = base; i < static_cast<int>(batch.vertices.size()); ++i)
                batch.vertices[i].color = {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f};
            for (int i = plane.indexBegin; i < plane.indexEnd; ++i)
                batch.indices.push_back(base + wall_indices_[i]);
            return;
        }
        if (!sprite.tex) return;
        sprite.tex->load();
        const int frameIdx = sprite.animationPhase
            ? TextureManager::cyclicFrameIndex(*sprite.tex, animTimeSec, *sprite.animationPhase)
            : 0;
        auto* texture = sprite.tex->getTexture(frameIdx);
        if (!texture) return;
        const float scaledW = static_cast<float>(sprite.tex->w) * sprite.spriteScale;
        const float scaledH = static_cast<float>(sprite.tex->h) * sprite.spriteScale;
        const float left = -static_cast<float>(sprite.tex->dx);
        const float right = scaledW - static_cast<float>(sprite.tex->dx);
        float top = static_cast<float>(sprite.tex->dy);
        const bool prop = sprite.silhouetteOpacity > 0 || (sprite.selfLit && sprite.animationPhase.has_value());
        if (prop || (sprite.isRoleSprite && sprite.rot == 0 && !sprite.faceCamera))
        {
            const auto bounds = BattleSceneRenderMath::paperSilhouetteBounds({0, 0, sprite.tex->w, sprite.tex->h},
                sprite.tex->alphaBounds(), prop ? &sprite.tex->shadowFootprint(frameIdx) : nullptr);
            top = BattleSceneRenderMath::groundedSilhouetteTop(top, sprite.spriteScale, bounds);
        }
        const float bottom = top - scaledH;
        auto localPoint = [&](float x, float z)
        {
            if (sprite.faceCamera)
            {
                return sprite.anchor + paperRight * x + cameraUp * z;
            }
            if (sprite.rot == 90)
            {
                return sprite.anchor + paperRight * -z + Pointf{ 0, 0, x };
            }
            if (sprite.rot == 270)
            {
                return sprite.anchor + paperRight * z + Pointf{ 0, 0, -x };
            }
            return sprite.anchor + paperRight * x + Pointf{ 0, 0, z };
        };
        const std::array<Pointf, 4> world{
            localPoint(left, top),
            localPoint(right, top),
            localPoint(right, bottom),
            localPoint(left, bottom),
        };
        const auto sourceCorners = [](Rect rect) {
            const float l = float(rect.x), t = float(rect.y);
            const float r = l + rect.w, b = t + rect.h;
            return std::array<FPoint, 4>{FPoint{l, t}, FPoint{r, t}, FPoint{r, b}, FPoint{l, b}};
        };
        const auto source = sourceCorners(sprite.tex->sourceRect(frameIdx));
        Color color = sprite.color;
        color.a = sprite.alpha;
        if (sprite.isRoleSprite || sprite.usePerspectiveMesh)
        {
            constexpr int maxCellSize = 64;
            const int columnCount = std::clamp((sprite.tex->w + maxCellSize - 1) / maxCellSize, 1, 16);
            const int rowCount = std::clamp((sprite.tex->h + maxCellSize - 1) / maxCellSize, 1, 16);
            const BattleFogOfWar* surfaceLighting = (!sprite.faceCamera && !sprite.isRoleSprite && sprite.rot == 0)
                ? &fog : nullptr;
            const bool needsWhiteMask = sprite.white > 0;
            const bool rendered = renderPaperProjectedPlane(ctx.lightingRenderer, camera, texture, world, source,
                columnCount, rowCount, color, surfaceLighting, needsWhiteMask);
            if (!rendered) return;
            if (sprite.unitId >= 0)
            {
                // Share the 2D body bounds, excluding transparent margins, and clip against the near plane before projecting.
                const float bodyTop = std::min(128.0f, top);
                const std::array<Pointf, 4> corners{
                    localPoint(-36, bodyTop), localPoint(36, bodyTop),
                    localPoint(36, -8), localPoint(-36, -8)
                };
                if (const auto bounds = KysChess::projectClippedPaperQuadBounds(
                        corners,
                        camera.getNearPlane(),
                        camera.viewportWidth(),
                        camera.viewportHeight(),
                        [&](Pointf p) { return camera.getDepth(p); },
                        [&](Pointf p) { return camera.project(p); }))
                {
                    const float scaleX = float(engine->getUIWidth()) / sceneW;
                    const float scaleY = float(engine->getUIHeight()) / sceneH;
                    ctx.pieceHitTargets.push_back({ sprite.unitId,
                        { bounds->minX * scaleX, bounds->minY * scaleY,
                          (bounds->maxX - bounds->minX) * scaleX, (bounds->maxY - bounds->minY) * scaleY } });
                }
            }
            if (sprite.unitId >= 0 && sprite.white == 0 && fog.hasLights())
            {
                // Flush the Paper batch only when the actor is actually lit and about to draw an additive layer.
                ctx.lightingRenderer.drawPaperActor(
                    *sprite.tex, fog, sprite.anchor, paperRight, camera, sprite.alpha,
                    [this] { flushPaperMeshBatch(); });
            }
            if (needsWhiteMask)
            {
                flushPaperMeshBatch();
                sprite.tex->createWhiteTexture();
                if (sprite.tex->tex_white)
                {
                    const auto whiteOrigin = sprite.tex->whiteSourceOrigin();
                    const float shiftX = whiteOrigin.x - source[0].x;
                    const float shiftY = whiteOrigin.y - source[0].y;
                    if (shiftX != 0.0f || shiftY != 0.0f)
                    {
                        for (auto& uv : paper_plane_source_)
                        {
                            uv.x += shiftX;
                            uv.y += shiftY;
                        }
                    }
                    engine->renderTextureMesh(sprite.tex->tex_white, paper_plane_destination_, paper_plane_source_,
                        Color{255, 255, 255, sprite.white}, paper_plane_indices_);
                }
            }
        }
        else
        {
            renderPaperProjectedPlane(ctx.lightingRenderer, camera, texture, world, source, 1, 1, color);
            if (sprite.white > 0)
            {
                flushPaperMeshBatch();
                sprite.tex->createWhiteTexture();
                if (sprite.tex->tex_white)
                {
                    const auto whiteSource = sourceCorners(sprite.tex->whiteSourceRect());
                    renderPaperProjectedPlane(ctx.lightingRenderer, camera, sprite.tex->tex_white,
                        world, whiteSource, 1, 1, {255, 255, 255, sprite.white});
                }
            }
        }
    };

    const bool fogActive = ctx.common.fogOfWarActive();
    for (const auto index : paper_sprite_order_)
    {
        auto& sprite = sprites[index];
        if (sprite.wallLight)
        {
            if (!BattleSceneRenderMath::wallFacesCamera(sprite.world, cameraPosition)) continue;
            if (!sprite.wallLight->ornament)
            {
                // Flicker changes brightness. Only the supporting wall controls opacity.
                const auto value = std::uint8_t(255 * KysChess::BattleAtmosphere::lampFlicker(
                    ctx.atmosphere.caveStyle(), sprite.wallLight->mount, atmosphereTimeSec));
                sprite.color = {value, value, value, sprite.color.a};
            }
        }
        else if (ctx.atmosphere.caveStyle() == KysChess::CaveStyle::Spring && sprite.caveRock && sprite.curve.side)
            sprite.color = KysChess::BattleAtmosphere::springReflection(sprite.color, sprite.sortAnchor,
                ctx.battleMap.biomeKitPlan().caveChambers, atmosphereTimeSec);
        if (fogActive && !sprite.isRoleSprite && sprite.unitId < 0 && !sprite.faceCamera
            && sprite.receivesLocalLight())
            sprite.color = fog.spriteLight(sprite.sortAnchor, sprite.color);
        if (!sprite.faceCamera && !sprite.white && !sprite.selfLit && !sprite.caveRock)
            sprite.color = ctx.atmosphere.spriteLight(sprite.hasQuad ? sprite.sortAnchor : sprite.anchor,
                sprite.color, sprite.isRoleSprite);
        renderPaperTexture(sprite, index);
    }
    flushPaperMeshBatch();

    ctx.atmosphere.drawSceneOverlay(
        engine, sceneW, sceneH, ctx.cameraPos.x, ctx.cameraPos.y * 0.5f, atmosphereTimeSec);

    for (const auto& entry : roleBarAnchors)
    {
        const auto projected = camera.project(entry.head);
        if (projected.z <= camera.getNearPlane()) continue;
        const auto first = ctx.statusBarDraws.size();
        BattleSceneHud::collectRoleStatusBars(
            *entry.unit, projected.x, 0, ctx.activeRuntimeSession, ctx.statusBarDraws);
        int bottom{};
        for (auto i = first; i < ctx.statusBarDraws.size(); ++i)
        {
            const auto& rect = ctx.statusBarDraws[i].rectangle;
            bottom = std::max(bottom, rect.y + rect.h);
        }
        const int offset = static_cast<int>(std::round(projected.y)) - bottom - 3;
        for (auto i = first; i < ctx.statusBarDraws.size(); ++i)
            ctx.statusBarDraws[i].rectangle.y += offset;
    }
    engine->renderSquareTextures(ctx.statusBarDraws);

    if (!direct)
    {
        std::pmr::vector<BattleAirTearingRing> rings(frameMemory);
        rings.reserve(ctx.airTearing.waves().size());
        const Pointf scale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
        for (const auto& wave : ctx.airTearing.waves())
        {
            if ((!ctx.common.visibleInFog(wave.position, ctx.isFormationPreview)
                    && (wave.targetUnitId < 0
                        || !ctx.common.unitVisibleInFog(ctx.sceneUnits, wave.targetUnitId, ctx.isFormationPreview)))
                || camera.getDepth(wave.position) <= camera.getNearPlane())
            {
                continue;
            }
            const auto p0 = camera.project(wave.position);
            const auto p1 = camera.project(wave.position + paperRight * 24.0f);
            const float worldToScreen = std::hypot((p1.x - p0.x) * scale.x, (p1.y - p0.y) * scale.y) / 24.0f;
            rings.push_back(BattleAirTearing::project(wave, {p0.x * scale.x, p0.y * scale.y}, worldToScreen));
        }
        BattleSceneRenderCommon::renderRefractedBattleScene(rings, ctx.airTearingMesh, frameMemory);
    }

    const Pointf uiScale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
    ctx.common.drawWugongEffects(
        ctx.sceneUnits,
        ctx.statusVfx,
        ctx.attackEffects,
        ctx.isFormationPreview,
        [&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
        {
            const auto anchor = camera.project(position);
            if (anchor.z <= camera.getNearPlane()) return {};
            const auto tip = camera.project(position + direction * 24);
            const auto edge = camera.project(position + paperRight * 24);
            const float x = (edge.x - anchor.x) * uiScale.x, y = (edge.y - anchor.y) * uiScale.y;
            return BattleVfxProjection{{anchor.x * uiScale.x, anchor.y * uiScale.y},
                std::atan2((tip.y - anchor.y) * uiScale.y, (tip.x - anchor.x) * uiScale.x), std::sqrt(x * x + y * y) / 24};
        },
        frameMemory);

    std::pmr::vector<BattleFloatingTextDraw> textLabels(frameMemory);
    textLabels.reserve(ctx.textEffects.size());
    for (auto it = ctx.textEffects.rbegin(); it != ctx.textEffects.rend(); ++it)
    {
        const auto& text = *it;
        Pointf textWorld = text.FollowUnitId >= 0 && ctx.sceneUnits.requireRuntimeUnit(text.FollowUnitId).alive
            ? ctx.sceneUnits.presentationPosition(text.FollowUnitId) : text.Pos;
        if (text.FollowUnitId >= 0
            ? !ctx.common.unitVisibleInFog(ctx.sceneUnits, text.FollowUnitId, ctx.isFormationPreview)
            : !ctx.common.visibleInFog(textWorld, ctx.isFormationPreview))
        {
            continue;
        }
        double screenYOffset = 0.0;
        if (text.Type == 0)
        {
            screenYOffset = -static_cast<double>(text.Frame);
        }
        textWorld.z += BattleSceneRenderMath::paperFloatingTextAnchorZ();
        const auto projected = camera.project(textWorld);
        if (projected.z <= camera.getNearPlane()) continue;
        const float scaleX = float(engine->getUIWidth()) / sceneW;
        const float scaleY = float(engine->getUIHeight()) / sceneH;
        textLabels.push_back({&text,
            {projected.x * scaleX, projected.y * scaleY + float(screenYOffset)}, text.Size});
    }
    BattleSceneRenderCommon::drawBattleFloatingTexts(textLabels);
}
