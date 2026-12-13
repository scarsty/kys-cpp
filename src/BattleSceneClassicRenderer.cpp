#include "BattleSceneClassicRenderer.h"

#include "BattleMap.h"
#include "BattleSceneHud.h"
#include "BattleSceneRenderMath.h"
#include "TextureManager.h"
#include "battle/BattlePresentationVisuals.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr int TILE_W = 36;
constexpr int TILE_H = 18;
constexpr int COORD_COUNT = BATTLEMAP_COORD_COUNT;
constexpr float CAMERA_DEATH_ZOOM_SCALE = 0.5f;
constexpr double CORPSE_SHADOW_Y_OFFSET_RATIO = 0.1;
constexpr double CORPSE_BODY_SCALE_X = 0.5;
constexpr double CORPSE_BODY_SCALE_Y = 1.0;
constexpr int ROLE_STATUS_BAR_Y = -120;

void drawCliffMesh(Engine& engine, BattleLightingRenderer& lighting, const BattleFogOfWar& fog,
    TextureWarpper& tex, Pointf center, Point anchor, Color sideTint, Color capTint,
    const BattleSceneRenderMath::CaveCurve& cap, int mask, const BattleAtmosphereRenderer::CaveWallLight& light,
    float intensity, TextureWarpper* basalt, Point cell, const std::array<Color, 2>& basaltTints)
{
    // Sample the existing isometric tile at its unbent positions. The two visible
    // sides and the cap share vertices along their rim, including at tile joins.
    constexpr int maxSteps = BattleSceneRenderMath::CaveCurve::steps;
    const int n = cap.curved ? maxSteps : 1;
    std::array<SDL_Vertex, (maxSteps + 1) * (maxSteps + 5)> vertices;
    std::array<Pointf, vertices.size()> world;
    std::array<FPoint, vertices.size()> screen, uv;
    std::array<int, 6 * maxSteps * (maxSteps + 2)> indices;
    int vertexCount = 0, indexCount = 0;
    auto* texture = tex.getTexture();
    auto* sideTexture = basalt ? basalt->getTexture() : texture;
    const bool split = sideTexture != texture;
    const auto origin = tex.sourceOrigin();
    int lightStart{};
    auto surface = [&](const auto& curve, int rows, int edge, auto position) {
        const int first = vertexCount;
        const bool useStrip = basalt && curve.side;
        const auto src = useStrip ? BattleSceneRenderMath::basaltFace(basalt->sourceRect(), cell, edge) : Rect{};
        auto* material = curve.side ? sideTexture : texture;
        const Color tint = curve.side ? sideTint : capTint;
        SDL_FColor color{tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, tint.a / 255.f};
        if (useStrip)
        {
            const auto shade = basaltTints[edge - 1];
            color.r *= shade.r / 255.f;
            color.g *= shade.g / 255.f;
            color.b *= shade.b / 255.f;
        }
        if (edge == light.edge) lightStart = first;
        for (int j = 0; j <= rows; ++j)
            for (int i = 0; i <= n; ++i)
            {
                const float u = float(i) / n, v = float(j) / rows;
                const auto p = position(u, v);
                const auto shift = curve.offset(u, v);
                const int k = vertexCount++;
                screen[k] = {anchor.x + p.x + shift.x, anchor.y + p.y + shift.y * .5f};
                uv[k] = useStrip ? FPoint{src.x + src.w * u, src.y + src.h * v}
                                 : FPoint{origin.x + (tex.dx + p.x) * 2, origin.y + (tex.dy + p.y) * 2};
                vertices[k] = {screen[k], color, {uv[k].x / material->w, uv[k].y / material->h}};
                const float z = curve.side ? 88.f * (1 - v) : 88.f;
                world[k] = center + Pointf{p.x, 2 * (p.y + z + KysChess::kClassicTileCenterOffsetPx), z} + shift;
            }
        auto batch = std::span(indices).subspan(indexCount, n * rows * 6);
        BattleSceneRenderMath::writeGridIndices(n, rows, batch);
        // On separate atlas pages the cap is submitted with its own vertex span.
        if (curve.side || !split)
            for (auto& index : batch) index += first;
        indexCount += int(batch.size());
    };
    constexpr float top = -88.f - KysChess::kClassicTileCenterOffsetPx;
    if (!(mask & 2)) surface(cap.edge(1), 1, 1, [](float u, float v) {
        return FPoint{TILE_W * (1 - u), top + TILE_H * u + 88 * v};
    });
    if (!(mask & 4)) surface(cap.edge(2), 1, 2, [](float u, float v) {
        return FPoint{-TILE_W * u, top + TILE_H * (1 - u) + 88 * v};
    });
    const int sideVertices = vertexCount, sideIndices = indexCount;
    surface(cap, n, 0, [](float u, float v) {
        return FPoint{TILE_W * (u - v), top + TILE_H * (u + v - 1)};
    });
    if (split)
        engine.renderTexturedGeometry(sideTexture, std::span(vertices).first(sideVertices), std::span(indices).first(sideIndices));
    engine.renderTexturedGeometry(texture, std::span(vertices).first(vertexCount).subspan(split ? sideVertices : 0),
        std::span(indices).first(indexCount).subspan(split ? sideIndices : 0));
    if (fog.hasLights() && sideVertices)
        lighting.drawSurface(sideTexture, fog, std::span(world).first(sideVertices), std::span(screen).first(sideVertices),
            std::span(uv).first(sideVertices), std::span(indices).first(sideIndices));
    if (light.texture)
    {
        // Reuse the lit wall's projected vertices, including its isometric shear and curved ends.
        auto* atlas = light.texture;
        const auto src = light.source;
        auto face = std::span(vertices).subspan(lightStart, 2 * (n + 1));
        for (int j = 0; j <= 1; ++j)
            for (int i = 0; i <= n; ++i)
            {
                auto& vertex = face[j * (n + 1) + i];
                vertex.color = {intensity, intensity, intensity, 1};
                vertex.tex_coord = {(src.x + src.w * float(i) / n) / atlas->w, float(src.y + src.h * j) / atlas->h};
            }
        BattleSceneRenderMath::writeGridIndices(n, 1, std::span(indices).first(6 * n));
        engine.renderTexturedGeometry(atlas, face, std::span(indices).first(6 * n));
        if (light.ornament)
        {
            // The crescent is inset in the wall. A hanging lantern stays upright.
            const auto a = face.front().position, b = face[n].position;
            const FPoint mid{(a.x + b.x) * .5f, (a.y + b.y) * .5f};
            const float extent = light.ornamentSize;
            const float width = light.inset ? extent / std::sqrt(2.f) : extent;
            const float shear = light.inset ? (light.edge == 1 ? -.5f : .5f) : 0.f;
            const float left = mid.x - width * .5f;
            const float y = mid.y + 88 * (1 - KysChess::CaveArt::mountHeight) - extent * .5f;
            const auto crop = light.crop;
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i)
                    vertices[j * 2 + i] = {{left + width * i, y + extent * j + shear * width * (i - .5f)}, {1, 1, 1, 1},
                        {float(crop.x + crop.w * i) / light.ornament->w, float(crop.y + crop.h * j) / light.ornament->h}};
            BattleSceneRenderMath::writeGridIndices(1, 1, std::span(indices).first(6));
            engine.renderTexturedGeometry(light.ornament, std::span(vertices).first(4), std::span(indices).first(6));
        }
    }
}

double corpseShadowY(const Pointf& position, const TextureWarpper& tex)
{
    return BattleSceneRenderCommon::renderGroundY(position) + tex.dy * CORPSE_SHADOW_Y_OFFSET_RATIO;
}

Point corpseShadowRenderPosition(
    const TextureWarpper& tex,
    const Point& bodyRenderPosition,
    double bodyScaleX,
    double bodyScaleY,
    double shadowScaleX,
    double shadowScaleY)
{
    const double bodyCenterX = bodyRenderPosition.x - tex.dx + tex.w * bodyScaleX / 2.0;
    const double bodyCenterY = bodyRenderPosition.y - tex.dy + tex.h * bodyScaleY / 2.0;
    return {
        static_cast<int>(bodyCenterX - tex.w * shadowScaleX / 2.0 + tex.dx),
        static_cast<int>(bodyCenterY - tex.h * shadowScaleY / 2.0 + tex.dy),
    };
}

Point rotatedAnchorRenderPosition(
    const TextureWarpper& tex,
    int anchorX,
    int anchorY,
    double zoomX,
    double zoomY,
    double angle)
{
    if (angle == 0.0)
    {
        return { anchorX, anchorY };
    }

    const double width = tex.w * zoomX;
    const double height = tex.h * zoomY;
    const double centerX = width / 2.0;
    const double centerY = height / 2.0;
    const double localAnchorX = tex.dx - centerX;
    const double localAnchorY = tex.dy - centerY;
    const double radians = angle * M_PI / 180.0;
    const double rotatedAnchorX = localAnchorX * std::cos(radians) - localAnchorY * std::sin(radians);
    const double rotatedAnchorY = localAnchorX * std::sin(radians) + localAnchorY * std::cos(radians);

    return {
        static_cast<int>(anchorX + tex.dx - centerX - rotatedAnchorX),
        static_cast<int>(anchorY + tex.dy - centerY - rotatedAnchorY),
    };
}
}    // namespace

void BattleSceneClassicRenderer::invalidateBuildings()
{
    classic_building_center_.reset();
}

void BattleSceneClassicRenderer::drawClassicFog(
    const Context& ctx,
    const Rect& source,
    const Rect& destination)
{
    const auto& fog = ctx.common.fog();
    const float extent = fog.extent();
    auto project = [&](float x, float y) -> FPoint
    {
        return {destination.x + (x - source.x), destination.y + (y * 0.5f - source.y)};
    };
    const float left = static_cast<float>(source.x), right = static_cast<float>(source.x + source.w);
    const float top = source.y * 2.0f, bottom = (source.y + source.h) * 2.0f;
    if (ctx.common.fogOfWarActive())
    {
        const std::array vertices{project(left, top), project(right, top), project(right, bottom), project(left, bottom)};
        auto texel = [&](float x, float y) -> FPoint
        {
            return {0.5f + x / extent * (fog.textureSize() - 1), 0.5f + y / extent * (fog.textureSize() - 1)};
        };
        const std::array uv{texel(left, top), texel(right, top), texel(right, bottom), texel(left, bottom)};
        Engine::getInstance()->renderTextureMesh(
            ctx.common.fogTexture(), vertices, uv, Color{255, 255, 255, 255}, std::array{0, 1, 2, 2, 3, 0});
    }
    auto* earth = Engine::getInstance()->getTexture("earth_base");
    if (!earth) return;
    int width{}, height{};
    Engine::getTextureSize(earth, width, height);
    const float offsetX = std::max(0.0f, (width - extent) * .5f);
    const float offsetY = std::max(0.0f, (height - extent * .5f) * .5f) + TILE_H * 2;
    const float x0 = std::max(0.0f, left), x1 = std::min(extent, right);
    const float y0 = std::max(-float(TILE_H * 4), top), y1 = std::min(extent - TILE_H * 4, bottom);
    if (x1 <= x0 || y1 <= y0) return;
    if (!fog.hasLightInBounds({x0, y0, 0}, {x1, y1, 0}, true)) return;
    const int columns = std::max(1, int(std::ceil((x1 - x0) / 32)));
    const int rows = std::max(1, int(std::ceil((y1 - y0) / 32)));
    const int vertexCount = (columns + 1) * (rows + 1);
    auto& world = classic_ground_light_world_;
    auto& screen = classic_ground_light_screen_;
    auto& sourceUv = classic_ground_light_uv_;
    auto& indices = classic_ground_light_indices_;
    world.resize(vertexCount);
    screen.resize(vertexCount);
    sourceUv.resize(vertexCount);
    const std::array gridSize{columns, rows};
    if (classic_ground_light_grid_size_ != gridSize)
    {
        indices.resize(columns * rows * 6);
        BattleSceneRenderMath::writeGridIndices(columns, rows, indices);
        classic_ground_light_grid_size_ = gridSize;
    }
    for (int row = 0; row <= rows; ++row)
    {
        const float y = std::lerp(y0, y1, float(row) / rows);
        for (int column = 0; column <= columns; ++column)
        {
            const int index = row * (columns + 1) + column;
            const float x = std::lerp(x0, x1, float(column) / columns);
            world[index] = {x, y, 0};
            screen[index] = project(x, y);
            sourceUv[index] = {x + offsetX, y * .5f + offsetY};
        }
    }
    ctx.lightingRenderer.drawSurface(earth, fog, world, screen, sourceUv, indices, true);
}

void BattleSceneClassicRenderer::updateClassicBuildings(const Context& ctx, Point cameraCell)
{
    if (classic_building_center_ && classic_building_center_->x == cameraCell.x
        && classic_building_center_->y == cameraCell.y)
    {
        return;
    }
    classic_building_center_ = cameraCell;
    classic_buildings_.clear();
    TextureWarpper* basalt{};
    const auto& kitPlan = ctx.battleMap.biomeKitPlan();
    auto* beacon = kitPlan.mountedLights.empty() ? nullptr :
        BattleSceneMapState::resolveBiomeKitTexture(kitPlan.mountedLightSprite);
    if (!kitPlan.mountedLights.empty() && kitPlan.mountedLightSprite.valid() && !beacon)
        classic_building_center_.reset();
    for (int sum = -ctx.viewSumRegion - 4; sum <= ctx.viewSumRegion + 15; ++sum)
        for (int i = -ctx.viewWidthRegion - 2; i <= ctx.viewWidthRegion + 2; ++i)
        {
            const int x = cameraCell.x + i + sum / 2;
            const int y = cameraCell.y - i + sum - sum / 2;
            if (ctx.battleMap.isOutLine(x, y)) continue;
            const auto position = ctx.battleMap.pos45To90(x, y);
            const int animPhase = x * 3 + y * 5;
            const auto& cell = kitPlan.at(x, y);
            for (const auto ref : {cell.foregroundPrimary, cell.foregroundSecondary})
            {
                if (auto* texture = BattleSceneMapState::resolveBiomeKitTexture(ref))
                {
                    classic_buildings_.push_back({
                        .tex = texture,
                        .p = {float(position.x), float(position.y)},
                        .color = ref.pack == KysChess::BiomeKitPack::MountainCave
                            ? ctx.atmosphere.caveRockLight({255, 255, 255, 255})
                            : Color{255, 255, 255, 255},
                        .scale = KysChess::kBiomeKitSpriteScale,
                        .selfLit = ref.pack == KysChess::BiomeKitPack::MountainCave || ctx.atmosphere.selfLit(ref),
                        .animationPhase = animPhase,
                        .silhouetteOpacity = ctx.atmosphere.silhouetteOpacity(ref),
                    });
                    if (BattleSceneRenderMath::isBiomeKitCaveRock(cell) && ref.pack == KysChess::BiomeKitPack::MountainCave)
                    {
                        auto& rock = classic_buildings_.back();
                        rock.curve = BattleSceneRenderMath::CaveCurve::cap(kitPlan, x, y);
                        const int mask = ref.spriteId - KysChess::CaveKitSprite::kCaveCliffBase;
                        rock.caveMask = mask < 0 ? 15 : mask;
                        if ((rock.caveMask & 6) != 6 && BattleSceneRenderMath::usesSanctumBasalt(cell))
                        {
                            if (!basalt) basalt = BattleSceneMapState::resolveBiomeKitTexture(cell.paperWallSide);
                            if (!basalt) classic_building_center_.reset();
                            rock.basalt = basalt;
                            rock.caveCell = {x, y};
                        }
                        if (cell.caveLightEdge)
                            rock.wallLight = ctx.atmosphere.caveWallLight(x, y, cell, beacon);
                    }
                }
            }
        }
    if (beacon)
    {
        for (const auto& light : kitPlan.mountedLights)
        {
            const auto cell = light.cell;
            if (kitPlan.at(cell.x, cell.y).caveLightEdge) continue;
            if (!BattleSceneRenderMath::inBuildingRegion(cell, cameraCell, ctx.viewWidthRegion + 2,
                -ctx.viewSumRegion - 4, ctx.viewSumRegion + 15)) continue;
            const auto p = ctx.battleMap.pos45To90(cell.x, cell.y) + KysChess::BattleAtmosphere::beaconAnchor(
                kitPlan.at(cell.x, cell.y), light.spill, KysChess::BattleShadowLayout::ClassicIsometric);
            classic_buildings_.push_back({.tex = beacon, .p = p, .scale = KysChess::kBiomeKitSpriteScale, .selfLit = true});
        }
    }
}

void BattleSceneClassicRenderer::draw(const Context& ctx, std::pmr::memory_resource* frameMemory)
{
    constexpr int kCullMargin = 96;

    auto* engine = Engine::getInstance();
    const int w = ctx.renderCenterX * 2;
    const int h = ctx.renderCenterY * 2;

    // Render directly into the scene target at 1:1 world offset, avoiding the 4608x2304 intermediate target.
    engine->setRenderTarget("scene");
    engine->fillColor({ 0, 0, 0, 255 }, 0, 0, w, h, BLENDMODE_NONE);

    const Point cameraCell = ctx.battleMap.pos90To45(ctx.cameraPos.x, ctx.cameraPos.y);

    Rect baseRect0 = { int(ctx.cameraPos.x - ctx.renderCenterX - ctx.jitterX),
        int(ctx.cameraPos.y / 2 - ctx.renderCenterY - ctx.jitterY), w, h };
    Rect rect1 = { 0, 0, w, h };
    if (baseRect0.x < 0)
    {
        rect1.x = -baseRect0.x;
        baseRect0.x = 0;
        baseRect0.w = w - rect1.x;
    }
    if (baseRect0.y < 0)
    {
        rect1.y = -baseRect0.y;
        baseRect0.y = 0;
        baseRect0.h = h - rect1.y;
    }
    baseRect0.w = std::min(baseRect0.w, COORD_COUNT * TILE_W * 2 - baseRect0.x);
    baseRect0.h = std::min(baseRect0.h, COORD_COUNT * TILE_H * 2 - baseRect0.y);

    Rect rect0 = baseRect0;
    if (ctx.closeUpActive)
    {
        const int zoomedW = std::max(1, int(rect0.w * CAMERA_DEATH_ZOOM_SCALE + 0.5f));
        const int zoomedH = std::max(1, int(rect0.h * CAMERA_DEATH_ZOOM_SCALE + 0.5f));
        rect0.x += (rect0.w - zoomedW) / 2;
        rect0.y += (rect0.h - zoomedH) / 2 - 20;
        rect0.w = zoomedW;
        rect0.h = zoomedH;
        rect0.x = std::max(0, std::min(rect0.x, COORD_COUNT * TILE_W * 2 - rect0.w));
        rect0.y = std::max(0, std::min(rect0.y, COORD_COUNT * TILE_H * 2 - rect0.h));
    }

    Rect clear_rect = {
        baseRect0.x - kCullMargin,
        baseRect0.y - kCullMargin,
        baseRect0.w + kCullMargin * 2,
        baseRect0.h + kCullMargin * 2
    };
    clear_rect.x = std::max(0, clear_rect.x);
    clear_rect.y = std::max(0, clear_rect.y);
    clear_rect.w = std::min(clear_rect.w, COORD_COUNT * TILE_W * 2 - clear_rect.x);
    clear_rect.h = std::min(clear_rect.h, COORD_COUNT * TILE_H * 2 - clear_rect.y);

    auto is_visible_world = [&](double world_x, double world_y) -> bool
    {
        return world_x >= clear_rect.x && world_x <= clear_rect.x + clear_rect.w
            && world_y >= clear_rect.y && world_y <= clear_rect.y + clear_rect.h;
    };
    auto renderWorldX = [&](double world_x) -> int
    {
        return rect1.x + int(world_x - baseRect0.x);
    };
    auto renderWorldY = [&](double world_y) -> int
    {
        return rect1.y + int(world_y - baseRect0.y);
    };
    const auto& kitPlan = ctx.battleMap.biomeKitPlan();
    {
        // Render 2x HiDPI modular biome ground tiles directly for crisp supersampling without a 4608x2304 target.
        auto* textures = TextureManager::getInstance();
        TextureManager::RenderInfo info{};
        info.zoom_x = KysChess::kBiomeKitSpriteScale;
        info.zoom_y = KysChess::kBiomeKitSpriteScale;
        Texture* page{};
        auto flushGround = [&] {
            if (ground_indices_.empty()) return;
            engine->setColor(page, {255, 255, 255, 255});
            engine->renderTexturedGeometry(page, ground_vertices_, ground_indices_);
            ground_vertices_.clear();
            ground_indices_.clear();
        };
        auto drawKitGround = [&](KysChess::BiomeKitSpriteRef ref, int screenX, int screenY) {
            auto* tex = BattleSceneMapState::resolveBiomeKitTexture(ref);
            if (!tex) return;
            if (tex->count > 1 || info.animationPhase)
            {
                flushGround();
                textures->renderTexture(tex, screenX, screenY, info);
                return;
            }
            const int left = screenX - tex->dx, top = screenY - tex->dy;
            const int tileWidth = int(tex->w * info.zoom_x), tileHeight = int(tex->h * info.zoom_y);
            if (left >= w || top >= h || left + tileWidth <= 0 || top + tileHeight <= 0) return;
            if (tex->getTexture() != page)
            {
                flushGround();
                page = tex->getTexture();
            }
            const auto src = tex->sourceRect();
            const float x = static_cast<float>(left);
            const float y = static_cast<float>(top);
            const float right = x + tileWidth;
            const float bottom = y + tileHeight;
            const float u = float(src.x) / page->w, v = float(src.y) / page->h;
            const float u1 = float(src.x + src.w) / page->w, v1 = float(src.y + src.h) / page->h;
            constexpr SDL_FColor white{1, 1, 1, 1};
            const int base = static_cast<int>(ground_vertices_.size());
            ground_vertices_.insert(ground_vertices_.end(), {
                {{x, y}, white, {u, v}}, {{right, y}, white, {u1, v}},
                {{right, bottom}, white, {u1, v1}}, {{x, bottom}, white, {u, v1}}
            });
            ground_indices_.insert(ground_indices_.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        };
        for (int sum = -ctx.viewSumRegion - 4; sum <= ctx.viewSumRegion + 15; ++sum)
            for (int i = -ctx.viewWidthRegion - 2; i <= ctx.viewWidthRegion + 2; ++i)
            {
                const int ix = cameraCell.x + i + (sum / 2);
                const int iy = cameraCell.y - i + (sum - sum / 2);
                const auto p = ctx.battleMap.pos45To90(ix, iy);
                const int sx = renderWorldX(p.x);
                const int sy = renderWorldY(p.y / 2.0);
                if (ctx.battleMap.isOutLine(ix, iy))
                {
                    drawKitGround(kitPlan.extendedGround(ix, iy), sx, sy);
                    continue;
                }
                const auto& cell = kitPlan.at(ix, iy);
                if (!cell.ground.valid()) continue;
                drawKitGround(cell.ground, sx, sy);
                drawKitGround(cell.groundOverlay, sx, sy);
                drawKitGround(cell.groundSecondaryOverlay, sx, sy);
            }
        flushGround();
        info.animationPhase = 0;
        for (const auto& tile : kitPlan.groundAnimations)
        {
            const auto p = ctx.battleMap.pos45To90(tile.cell.x, tile.cell.y);
            if (is_visible_world(p.x, p.y / 2.0))
            {
                drawKitGround(tile.sprite, renderWorldX(p.x), renderWorldY(p.y / 2.0));
            }
        }
    }
    const double atmosphereTimeSec = static_cast<double>(SDL_GetTicks()) * 0.001;
    const double animTimeSec = static_cast<double>(engine->presentedTicks()) * 0.001;
    updateClassicBuildings(ctx, cameraCell);

    std::pmr::vector<BattlePreparedActorSprite> preparedActors(frameMemory);
    ctx.common.prepareActorSprites(
        preparedActors, ctx.sceneUnits, ctx.hurtFlashTimers, ctx.isFormationPreview, ctx.battleEnded);

    classic_shadow_casters_.clear();
    auto appendClassicCaster = [&](TextureWarpper* tex, float footX, float footY, float scale, float opacity,
        std::optional<int> phase, float contactRadius, float contactOpacity, bool animatedActor,
        float altitude = 0.0f) {
        if (!tex || opacity <= 0.0f) return;
        tex->load();
        const int frameIdx = phase
            ? TextureManager::cyclicFrameIndex(*tex, animTimeSec, *phase)
            : 0;
        auto* rawTex = tex->getTexture(frameIdx);
        if (!rawTex) return;
        const Rect src = tex->sourceRect(frameIdx);
        classic_shadow_casters_.push_back(KysChess::BattleAtmosphere::makeClassicSilhouetteCaster(
            rawTex,
            SDL_Rect{ src.x, src.y, src.w, src.h },
            static_cast<float>(src.w),
            static_cast<float>(src.h),
            static_cast<float>(tex->dx),
            static_cast<float>(tex->dy),
            footX,
            footY,
            scale / tex->pixelsPerUnit,
            opacity,
            tex->shadowFootprint(frameIdx),
            contactRadius,
            contactOpacity,
            animatedActor,
            altitude));
    };
    for (const auto& b : classic_buildings_)
    {
        if (b.silhouetteOpacity == 0 || !b.tex) continue;
        appendClassicCaster(
            b.tex,
            static_cast<float>(renderWorldX(b.p.x)),
            static_cast<float>(renderWorldY(b.p.y / 2.0)),
            b.scale,
            b.silhouetteOpacity * b.alpha / 255.0f,
            b.animationPhase,
            0.0f,
            0.0f,
            false);
    }
    for (const auto& actor : preparedActors)
    {
        if (!actor.castsShadow) continue;
        const float altScale = std::max(0.55f, 1.0f - actor.position.z / 160.0f);
        const float altAlpha = std::max(0.35f, 1.0f - actor.position.z / 140.0f);
        appendClassicCaster(
            actor.tex,
            static_cast<float>(renderWorldX(actor.position.x)),
            static_cast<float>(renderWorldY(actor.position.y / 2.0)),
            1.0f,
            1.0f,
            std::nullopt,
            11.0f * altScale,
            0.16f * altAlpha,
            true,
            static_cast<float>(actor.position.z));
    }
    ctx.atmosphere.updateCastShadows(
        kitPlan, cameraCell, ctx.viewWidthRegion, ctx.viewSumRegion);
    ctx.atmosphere.drawClassicGroundLighting(
        engine, baseRect0, rect1, w, h, atmosphereTimeSec, classic_shadow_casters_);

    for (const auto& area : ctx.areaEffects.areas)
    {
        auto* texture = battleCommonVfxTexture(battleAreaCommonVfx(area.style),
            std::max(0, ctx.areaEffects.frame - area.createdFrame));
        if (!texture)
        {
            continue;
        }
        const double diameter = 2.0 * area.radiusTiles * area.tileWidth;
        const double centerY = area.center.y / 2.0;
        const int left = renderWorldX(area.center.x - diameter / 2.0);
        const int right = renderWorldX(area.center.x + diameter / 2.0);
        const int top = renderWorldY(centerY - diameter / 4.0);
        const int bottom = renderWorldY(centerY + diameter / 4.0);
        TextureManager::getInstance()->renderTexture(
            texture,
            left,
            top,
            TextureManager::RenderInfo{
                { 255, 255, 255, 255 },
                KysChess::Battle::battleAreaVisualAlpha(area, ctx.areaEffects.frame),
            },
            std::max(1, right - left),
            std::max(1, bottom - top));
    }

    drawClassicFog(ctx, baseRect0, rect1);
    ctx.common.drawGroundSlams(
        ctx.sceneUnits,
        ctx.attackEffects,
        ctx.groundSlams,
        ctx.isFormationPreview,
        [&](Pointf p) -> std::optional<Pointf> {
            return Pointf{float(renderWorldX(p.x)), float(renderWorldY(BattleSceneRenderCommon::renderGroundY(p)))};
        },
        frameMemory);

    auto& draw_infos = classic_draw_infos_;
    draw_infos.clear();
    for (const auto& building : classic_buildings_)
    {
        auto* tex = building.tex;
        tex->load();
        const int left = renderWorldX(building.p.x) - tex->dx;
        const int top = renderWorldY(BattleSceneRenderCommon::renderGroundY(building.p)) - tex->dy;
        // Unphased multi-frame draws also advance the shared sprite animation state.
        if ((building.animationPhase || tex->count == 1) &&
            (left >= w || top >= h || left + tex->w * building.scale <= 0 || top + tex->h * building.scale <= 0))
            continue;
        draw_infos.push_back(building);
    }
    for (const auto& actor : preparedActors)
    {
        const auto& unit = *actor.unit;
        ClassicDrawInfo info;
        info.unitId = actor.castsShadow ? unit.id : -1;
        info.tex = actor.tex;
        info.p = actor.position;
        info.color = actor.color;
        info.alpha = 255;
        info.white = actor.white;
        if (!actor.castsShadow)
        {
            info.corpse = true;
            info.rot = actor.faceTowards >= 2 ? 90 : 270;
        }
        info.shadow = 1;
        draw_infos.emplace_back(std::move(info));
    }

    for (const auto& echo : ctx.roleEchoEffects)
    {
        const auto render = BattleSceneRenderCommon::roleEchoRenderState(ctx.sceneUnits, echo);
        if (!render || !ctx.common.unitVisibleInFog(ctx.sceneUnits, echo.SourceUnitId, ctx.isFormationPreview))
        {
            continue;
        }
        const auto& presentation = ctx.sceneUnits.requirePresentation(echo.SourceUnitId);
        ClassicDrawInfo info;
        info.p = render->position;
        info.tex = BattleSceneRenderCommon::fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                render->facing,
                echo.ActType,
                echo.Frame));
        if (!info.tex)
        {
            continue;
        }
        info.color = battleRoleEchoTint();
        info.alpha = static_cast<uint8_t>(std::clamp(battleRoleEchoRenderAlpha(echo), 0, 255));
        draw_infos.emplace_back(std::move(info));
    }

    for (const auto& ae : ctx.attackEffects)
    {
        Pointf effect_pos = ae.Pos;
        if (ae.FollowUnitId >= 0)
        {
            effect_pos = ctx.sceneUnits.requireRuntimeUnit(ae.FollowUnitId).motion.position + ae.Pos;
        }
        if (!is_visible_world(effect_pos.x, effect_pos.y / 2.0)
            || !ctx.common.effectVisibleInFog(ctx.sceneUnits, ae, effect_pos, ctx.isFormationPreview))
        {
            continue;
        }
        int frame = 0;
        if (ae.TotalEffectFrame > 0)
        {
            frame = ae.Frame % ae.TotalEffectFrame;
        }
        if (battleAttackUsesDirectionalSprite(ae) || !ae.CommonVfx) continue;
        auto* texture = battleCommonVfxTexture(*ae.CommonVfx, frame);
        if (!texture)
        {
            continue;
        }
        for (const auto& sample : battleAttackSpriteSamples(ae, effect_pos, frameMemory))
        {
            if (!ctx.common.effectVisibleInFog(ctx.sceneUnits, ae, sample.position, ctx.isFormationPreview)) continue;
            ClassicDrawInfo info;
            info.tex = texture;
            info.p = sample.position;
            info.color = ae.Tint;
            info.alpha = sample.alpha;
            info.emissive = true;
            info.shadow = 0;
            draw_infos.push_back(std::move(info));
        }
    }

    for (size_t i = 0; i < draw_infos.size(); ++i) draw_infos[i].insertionOrder = i;
    auto sort_building = [](const ClassicDrawInfo& d1, const ClassicDrawInfo& d2)
    {
        const auto& p1 = d1.p;
        const auto& p2 = d2.p;
        if (p1.y != p2.y)
        {
            return p1.y < p2.y;
        }
        if (p1.x != p2.x) return p1.x < p2.x;
        return d1.insertionOrder < d2.insertionOrder;
    };
    std::sort(draw_infos.begin(), draw_infos.end(), sort_building);

    // Shadows (corpses and software-renderer fallback when the silhouette shadow buffer is unavailable)
    for (auto& d : draw_infos)
    {
        if (d.shadow && (d.corpse || !ctx.atmosphere.usesSilhouetteShadows()))
        {
            d.tex->load();
            if (d.tex->getTexture())
            {
                double scalex = 1, scaley = 0.3;
                int yd = static_cast<int>(d.tex->dy * 0.7);
                if (d.rot)
                {
                    scalex = 0.3;
                    scaley = 1;
                    yd = static_cast<int>(d.tex->dy * 0.1);
                }
                double shadowY = d.p.y / 2.0 + yd;
                if (d.corpse)
                {
                    shadowY = corpseShadowY(d.p, *d.tex);
                }
                Point shadowRenderPosition = rotatedAnchorRenderPosition(
                    *d.tex,
                    renderWorldX(d.p.x),
                    renderWorldY(shadowY),
                    scalex,
                    scaley,
                    static_cast<double>(d.rot));
                if (d.corpse)
                {
                    const Point bodyRenderPosition = rotatedAnchorRenderPosition(
                        *d.tex,
                        renderWorldX(d.p.x),
                        renderWorldY(BattleSceneRenderCommon::renderGroundY(d.p)),
                        CORPSE_BODY_SCALE_X,
                        CORPSE_BODY_SCALE_Y,
                        static_cast<double>(d.rot));
                    shadowRenderPosition = corpseShadowRenderPosition(
                        *d.tex,
                        bodyRenderPosition,
                        CORPSE_BODY_SCALE_X,
                        CORPSE_BODY_SCALE_Y,
                        scalex,
                        scaley);
                    shadowRenderPosition.y += static_cast<int>(d.tex->dy * CORPSE_SHADOW_Y_OFFSET_RATIO);
                }
                TextureManager::getInstance()->renderTexture(d.tex, shadowRenderPosition.x, shadowRenderPosition.y,
                    TextureManager::RenderInfo{ { 32, 32, 32, 255 }, uint8_t(d.alpha / 2), scalex, scaley, double(d.rot) });
            }
        }
    }
    const bool fogActive = ctx.common.fogOfWarActive();
    const auto& fog = ctx.common.fog();
    std::array<Color, 2> basaltTints{};
    if (ctx.atmosphere.caveStyle() == KysChess::CaveStyle::Volcanic)
    {
        const auto corners = BattleSceneRenderMath::paperCaveCellCorners(0, 0, 0, TILE_W);
        for (int edge : {1, 2})
            basaltTints[edge - 1] = BattleSceneRenderMath::paperWallFaceTint(
                corners[edge], corners[edge + 1], ctx.atmosphere.sunLight().direction());
    }
    for (auto& d : draw_infos)
    {
        d.tex->load();
        if (!d.tex->getTexture())
        {
            continue;
        }

        double scaley = 1;
        const bool rock = d.caveMask >= 0;
        const Color capTint = rock ? KysChess::BattleAtmosphere::caveCapLight(d.color) : Color{};
        if (d.basalt) d.color = {255, 255, 255, 255};
        if (rock && ctx.atmosphere.caveStyle() == KysChess::CaveStyle::Spring)
            d.color = KysChess::BattleAtmosphere::springReflection(d.color, d.p, kitPlan.caveChambers, atmosphereTimeSec);
        if (fogActive && d.shadow == 0 && d.unitId < 0 && !d.emissive)
            d.color = fog.spriteLight(d.p, d.color);
        if (!d.emissive && !d.white && !d.selfLit)
            d.color = ctx.atmosphere.spriteLight(d.p, d.color, d.unitId >= 0 || d.corpse);
        if (d.rot)
        {
            scaley = CORPSE_BODY_SCALE_X;
        }
        const double scalex = scaley * d.scale;
        const double zoomY = (d.rot ? CORPSE_BODY_SCALE_Y : 1.0) * d.scale;
        Point renderPosition = rotatedAnchorRenderPosition(
            *d.tex,
            renderWorldX(d.p.x),
            renderWorldY(BattleSceneRenderCommon::renderGroundY(d.p)),
            scalex,
            zoomY,
            d.rot);
        if (d.emissive)
        {
            const auto anchored = BattleSceneRenderMath::directionalSpriteRenderPosition(
                {float(renderWorldX(d.p.x)), float(renderWorldY(BattleSceneRenderCommon::renderGroundY(d.p)))},
                {float(d.tex->w), float(d.tex->h)}, {float(d.tex->dx), float(d.tex->dy)},
                {float(scalex), float(zoomY)}, 0);
            renderPosition = {int(std::round(anchored.x)), int(std::round(anchored.y))};
        }
        if (rock && (d.curve.curved || (d.caveMask & 6) != 6))
        {
            const float intensity = d.wallLight.texture ? KysChess::BattleAtmosphere::lampFlicker(
                ctx.atmosphere.caveStyle(), d.wallLight.mount, atmosphereTimeSec) : 1.f;
            drawCliffMesh(*engine, ctx.lightingRenderer, fog, *d.tex, d.p, renderPosition, d.color, capTint,
                d.curve, d.caveMask, d.wallLight, intensity, d.basalt, d.caveCell, basaltTints);
            continue;
        }
        TextureManager::getInstance()->renderTexture(d.tex,
            renderPosition.x,
            renderPosition.y,
            TextureManager::RenderInfo{
                .c = rock ? capTint : d.color,
                .alpha = d.alpha,
                .zoom_x = scalex,
                .zoom_y = zoomY,
                .angle = static_cast<double>(d.rot),
                .white = d.white,
                .animationPhase = d.animationPhase,
            });
        if (!rock && !d.emissive && !d.corpse && d.white == 0)
        {
            const int litFrame = d.animationPhase
                ? TextureManager::cyclicFrameIndex(*d.tex, animTimeSec, *d.animationPhase)
                : 0;
            ctx.lightingRenderer.drawClassicActor(*d.tex, fog, d.p,
                {float(renderPosition.x), float(renderPosition.y)}, d.alpha, d.scale, litFrame);
        }
    }

    ctx.atmosphere.drawSceneOverlay(
        engine,
        w,
        h,
        static_cast<float>(baseRect0.x - rect1.x),
        static_cast<float>(baseRect0.y - rect1.y),
        atmosphereTimeSec,
        Rect{ rect1.x, rect1.y, baseRect0.w, baseRect0.h });

    for (const auto& unit : ctx.sceneUnits.runtimeUnits())
    {
        if (ctx.common.unitVisibleInFog(ctx.sceneUnits, unit.id, ctx.isFormationPreview)
            && is_visible_world(unit.motion.position.x, unit.motion.position.y / 2.0))
        {
            BattleSceneHud::collectRoleStatusBars(
                unit,
                renderWorldX(unit.motion.position.x),
                renderWorldY(unit.motion.position.y / 2.0) + ROLE_STATUS_BAR_Y,
                ctx.activeRuntimeSession,
                ctx.statusBarDraws);
        }
    }
    engine->renderSquareTextures(ctx.statusBarDraws);

    const int ui_w = engine->getUIWidth();
    const int ui_h = engine->getUIHeight();
    const std::optional<Rect> zoomSource = ctx.closeUpActive
        ? std::optional{BattleSceneRenderMath::classicZoomSourceRect(baseRect0, rect0, rect1, w, h)}
        : std::nullopt;
    const Rect activeSceneSource = zoomSource.value_or(Rect{0, 0, w, h});
    const auto overlay = BattleSceneRenderMath::makeClassicOverlayTransform(
        baseRect0, rect1, activeSceneSource, ui_w, ui_h);
    const float sizeScale = overlay.scale.x;

    std::pmr::vector<BattleAirTearingRing> rings(frameMemory);
    rings.reserve(ctx.airTearing.waves().size());
    for (const auto& wave : ctx.airTearing.waves())
    {
        if (!ctx.common.visibleInFog(wave.position, ctx.isFormationPreview)
            && (wave.targetUnitId < 0
                || !ctx.common.unitVisibleInFog(ctx.sceneUnits, wave.targetUnitId, ctx.isFormationPreview)))
        {
            continue;
        }
        const auto center = overlay.worldToUi(wave.position.x, BattleSceneRenderCommon::renderGroundY(wave.position));
        rings.push_back(BattleAirTearing::project(wave, {center.x, center.y}, sizeScale));
    }
    BattleSceneRenderCommon::renderRefractedBattleScene(rings, ctx.airTearingMesh, frameMemory, zoomSource);

    const auto projectUiPoint = [&](Pointf position) -> Pointf
    {
        const auto p = overlay.worldToUi(position.x, BattleSceneRenderCommon::renderGroundY(position));
        return {p.x, p.y};
    };
    ctx.common.drawWugongEffects(
        ctx.sceneUnits,
        ctx.statusVfx,
        ctx.attackEffects,
        ctx.isFormationPreview,
        [&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
        {
            return BattleVfxProjection{projectUiPoint(position),
                BattleSceneRenderMath::projectedProjectileAngle({0, 0}, {direction.x, direction.y * .5f}), sizeScale};
        },
        frameMemory);

    for (const auto& info : draw_infos)
    {
        if (info.unitId < 0) continue;
        const auto anchor = overlay.worldToUi(info.p.x, BattleSceneRenderCommon::renderGroundY(info.p));
        // Action sprites contain large transparent margins and weapon VFX; hit bounds cover only the unit body.
        const float height = std::min(128.0f, float(info.tex->dy));
        ctx.pieceHitTargets.push_back({info.unitId,
            {anchor.x - 36 * overlay.scale.x,
                anchor.y - height * overlay.scale.y,
                72 * overlay.scale.x, (height + 8) * overlay.scale.y}});
    }

    // Text effects (damage numbers etc.) - deferred for crisp rendering
    std::pmr::vector<BattleFloatingTextDraw> textLabels(frameMemory);
    textLabels.reserve(ctx.textEffects.size());
    for (auto it = ctx.textEffects.rbegin(); it != ctx.textEffects.rend(); ++it)
    {
        const auto& text = *it;
        const auto position = text.FollowUnitId >= 0 && ctx.sceneUnits.requireRuntimeUnit(text.FollowUnitId).alive
            ? ctx.sceneUnits.presentationPosition(text.FollowUnitId) : text.Pos;
        if (text.FollowUnitId >= 0
            ? !ctx.common.unitVisibleInFog(ctx.sceneUnits, text.FollowUnitId, ctx.isFormationPreview)
            : !ctx.common.visibleInFog(position, ctx.isFormationPreview))
        {
            continue;
        }
        const int rise = text.Type == 0 ? text.Frame : 0;
        const auto anchor = overlay.worldToUi(position.x,
            BattleSceneRenderCommon::renderGroundY(position) - BattleSceneRenderMath::paperFloatingTextAnchorZ());
        textLabels.push_back({&text, {anchor.x, anchor.y - float(rise)}, text.Size});
    }
    BattleSceneRenderCommon::drawBattleFloatingTexts(textLabels);
}
