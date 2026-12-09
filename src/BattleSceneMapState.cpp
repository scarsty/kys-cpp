#include "BattleSceneMapState.h"

#include "BiomeKit.h"
#include "Engine.h"
#include "GameUtil.h"
#include "Scene.h"
#include "TextureManager.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace
{
constexpr float PAPER_GROUND_EXTENSION_MARGIN_RATIO = 1.0f;
constexpr int PAPER_GROUND_EDGE_STRETCH_SOURCE_DIVISOR = 16;
}

void BattleSceneMapState::initialize(int coordCount)
{
    assert(coordCount > 0);
    coordCount_ = coordCount;
    earthLayer_.resize(coordCount_);
    buildingLayer_.resize(coordCount_);
}

void BattleSceneMapState::loadBattlefield(const KysChess::ChessBattlefieldDefinition& battlefield)
{
    assert(coordCount_ > 0);
    assert(battlefield.layers.size() == static_cast<std::size_t>(2 * coordCount_ * coordCount_));
    battlefieldId_ = battlefield.id;
    earth_extended_for_paper_ = false;
    baked_ground_overlay_cells_.clear();
    biome_kit_plan_ = KysChess::resolveBattlefieldBiomeKit(battlefield);
    for (int x = 0; x < coordCount_; ++x)
    {
        for (int y = 0; y < coordCount_; ++y)
        {
            const auto index = static_cast<std::size_t>(x + coordCount_ * y);
            earthLayer_.data(x, y) = battlefield.layers[index];
            buildingLayer_.data(x, y) = battlefield.layers[index + coordCount_ * coordCount_];
        }
    }
}

bool BattleSceneMapState::isOutLine(int x, int y)
{
    return x < 0 || x >= coordCount_ || y < 0 || y >= coordCount_;
}

bool BattleSceneMapState::isBuilding(int x, int y)
{
    if (biome_kit_plan_ && biome_kit_plan_->at(x, y).occupied)
    {
        return true;
    }
    return buildingLayer_.data(x, y) > 0;
}

bool BattleSceneMapState::isWater(int x, int y)
{
    const int num = earthLayer_.data(x, y) / 2;
    return (num >= 179 && num <= 181)
        || num == 261
        || num == 511
        || (num >= 662 && num <= 665)
        || num == 674;
}

bool BattleSceneMapState::canWalk45(int x, int y)
{
    return !isOutLine(x, y) && !isBuilding(x, y) && !isWater(x, y);
}

Pointf BattleSceneMapState::pos45To90(int x, int y) const
{
    Pointf p;
    p.x = static_cast<float>(-y * Scene::TILE_W + x * Scene::TILE_W + coordCount_ * Scene::TILE_W);
    p.y = static_cast<float>(y * Scene::TILE_W + x * Scene::TILE_W);
    return p;
}

Point BattleSceneMapState::pos90To45(double x, double y) const
{
    x -= coordCount_ * Scene::TILE_W;
    Point p;
    p.x = static_cast<int>(std::round((x / Scene::TILE_W + y / Scene::TILE_W) / 2));
    p.y = static_cast<int>(std::round((-x / Scene::TILE_W + y / Scene::TILE_W) / 2));
    return p;
}

Point BattleSceneMapState::positionOnWholeEarth(int x, int y, int renderCenterX, int renderCenterY) const
{
    Point p;
    p.x = -y * Scene::TILE_W + x * Scene::TILE_W + renderCenterX;
    p.y = y * Scene::TILE_H + x * Scene::TILE_H + renderCenterY;
    p.x += coordCount_ * Scene::TILE_W - renderCenterX;
    p.y += 2 * Scene::TILE_H - renderCenterY;
    return p;
}

bool BattleSceneMapState::hasBakedGroundOverlay(int x, int y) const
{
    if (x < 0 || x >= coordCount_ || y < 0 || y >= coordCount_
        || baked_ground_overlay_cells_.size() != static_cast<std::size_t>(coordCount_ * coordCount_))
    {
        return false;
    }
    return baked_ground_overlay_cells_[static_cast<std::size_t>(x + y * coordCount_)] != 0;
}

TextureWarpper* BattleSceneMapState::resolveBiomeKitTexture(KysChess::BiomeKitSpriteRef ref)
{
    if (!ref.valid())
    {
        return nullptr;
    }
    auto* textures = TextureManager::getInstance();
    const std::string group(KysChess::biomeKitTextureGroup(ref.pack));
    if (textures->prepareTexture(group, ref.spriteId, false) != TextureManager::Availability::Ready)
    {
        return nullptr;
    }
    auto* tex = textures->getTexture(group, ref.spriteId);
    if (!tex || !tex->hasImage || textures->prepareTexture(*tex, false) != TextureManager::Availability::Ready)
    {
        return nullptr;
    }
    tex->load();
    return tex->getTexture() ? tex : nullptr;
}

void BattleSceneMapState::makeEarthTexture(int renderCenterX, int renderCenterY, bool extendedForPaper)
{
    assert(coordCount_ > 0);
    assert(battlefieldId_ >= 0);

    baked_ground_overlay_cells_.assign(static_cast<std::size_t>(coordCount_ * coordCount_), 0);
    auto* engine = Engine::getInstance();
    if (GameUtil::isLegacyBrowser())
    {
        engine->destroyTexture("earth_base");
        earth_extended_for_paper_ = false;
        return;
    }

    auto* textureManager = TextureManager::getInstance();
    const int baseEarthW = coordCount_ * Scene::TILE_W * 2;
    const int baseEarthH = coordCount_ * Scene::TILE_H * 2;
    const int maxTextureSize = engine->getMaxTextureSize();

    Texture* earthBaseTexture = nullptr;
    int requestedBaseEarthW = baseEarthW;
    int requestedBaseEarthH = baseEarthH;
    int requestedGroundExtensionMargin = extendedForPaper
        ? std::max(0, static_cast<int>(std::round(coordCount_ * PAPER_GROUND_EXTENSION_MARGIN_RATIO)))
        : 0;
    for (int groundExtensionMargin = requestedGroundExtensionMargin; groundExtensionMargin >= 0;)
    {
        requestedBaseEarthW = baseEarthW + groundExtensionMargin * Scene::TILE_W * 4;
        requestedBaseEarthH = baseEarthH + groundExtensionMargin * Scene::TILE_H * 4;
        if (maxTextureSize <= 0
            || (requestedBaseEarthW <= maxTextureSize && requestedBaseEarthH <= maxTextureSize))
        {
            engine->createRenderedTexture("earth_base", requestedBaseEarthW, requestedBaseEarthH);
            earthBaseTexture = engine->getTexture("earth_base");
            if (earthBaseTexture)
            {
                break;
            }
        }
        if (groundExtensionMargin == 0)
        {
            break;
        }
        groundExtensionMargin /= 2;
    }

    if (!earthBaseTexture)
    {
        engine->destroyTexture("earth_base");
        earth_extended_for_paper_ = false;
        engine->resetRenderTarget();
        return;
    }

    int baseEarthTextureW = requestedBaseEarthW;
    int baseEarthTextureH = requestedBaseEarthH;
    engine->getTextureSize(earthBaseTexture, baseEarthTextureW, baseEarthTextureH);
    const int baseEarthOffsetX = std::max(0, (baseEarthTextureW - baseEarthW) / 2);
    const int baseEarthOffsetY = std::max(0, (baseEarthTextureH - baseEarthH) / 2);

    Engine::setTextureBlendMode(earthBaseTexture);
    SDL_SetTextureScaleMode(earthBaseTexture, extendedForPaper ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART);
    engine->setRenderTarget(earthBaseTexture);
    engine->fillColor({ 0, 0, 0, 0 }, 0, 0, baseEarthTextureW, baseEarthTextureH, BLENDMODE_NONE);

    struct GroundTile
    {
        TextureWarpper* texture = nullptr;
        KysChess::BiomeKitSpriteRef kitGround;
        KysChess::BiomeKitSpriteRef kitOverlay;
        KysChess::BiomeKitSpriteRef kitSecondaryOverlay;
        int ix = 0;
        int iy = 0;
    };
    struct GroundDrawTile
    {
        int sourceIndex = -1;
        int ix = 0;
        int iy = 0;
    };

    std::vector<GroundTile> groundTiles;
    groundTiles.reserve(coordCount_ * coordCount_);
    auto tileIndex = [&](int ix, int iy)
    {
        return ix + iy * coordCount_;
    };
    std::vector<int> groundTileIndices(coordCount_ * coordCount_, -1);
    std::vector<int> rowFirstValid(coordCount_, -1);
    std::vector<int> rowLastValid(coordCount_, -1);
    std::vector<int> columnFirstValid(coordCount_, -1);
    std::vector<int> columnLastValid(coordCount_, -1);
    for (int ix = 0; ix < coordCount_; ++ix)
    {
        for (int iy = 0; iy < coordCount_; ++iy)
        {
            GroundTile tile{};
            tile.ix = ix;
            tile.iy = iy;
            if (biome_kit_plan_)
            {
                const auto& cell = biome_kit_plan_->at(ix, iy);
                if (!cell.ground.valid())
                {
                    continue;
                }
                tile.texture = resolveBiomeKitTexture(cell.ground);
                if (!tile.texture)
                {
                    continue;
                }
                tile.kitGround = cell.ground;
                tile.kitOverlay = cell.groundOverlay;
                tile.kitSecondaryOverlay = cell.groundSecondaryOverlay;
            }
            else
            {
                const int num = earthLayer_.data(ix, iy) / 2;
                if (num <= 0)
                {
                    continue;
                }
                tile.texture = textureManager->getTexture("smap", num);
                if (!tile.texture)
                {
                    continue;
                }
            }
            const int sourceIndex = static_cast<int>(groundTiles.size());
            groundTiles.push_back(tile);
            groundTileIndices[tileIndex(ix, iy)] = sourceIndex;
            if (rowFirstValid[iy] < 0 || ix < rowFirstValid[iy])
            {
                rowFirstValid[iy] = ix;
            }
            if (rowLastValid[iy] < 0 || ix > rowLastValid[iy])
            {
                rowLastValid[iy] = ix;
            }
            if (columnFirstValid[ix] < 0 || iy < columnFirstValid[ix])
            {
                columnFirstValid[ix] = iy;
            }
            if (columnLastValid[ix] < 0 || iy > columnLastValid[ix])
            {
                columnLastValid[ix] = iy;
            }
        }
    }

    std::vector<int> edgeTileIndices;
    edgeTileIndices.reserve(groundTiles.size());
    constexpr int neighborOffsets[4][2] = {
        { -1, 0 },
        { 1, 0 },
        { 0, -1 },
        { 0, 1 },
    };
    for (int i = 0; i < static_cast<int>(groundTiles.size()); ++i)
    {
        const auto& tile = groundTiles[i];
        bool isEdge = false;
        for (const auto& offset : neighborOffsets)
        {
            const int nx = tile.ix + offset[0];
            const int ny = tile.iy + offset[1];
            if (nx < 0 || nx >= coordCount_ || ny < 0 || ny >= coordCount_
                || groundTileIndices[tileIndex(nx, ny)] < 0)
            {
                isEdge = true;
                break;
            }
        }
        if (isEdge)
        {
            edgeTileIndices.push_back(i);
        }
    }
    if (edgeTileIndices.empty())
    {
        for (int i = 0; i < static_cast<int>(groundTiles.size()); ++i)
        {
            edgeTileIndices.push_back(i);
        }
    }

    auto originalTileIndex = [&](int ix, int iy)
    {
        if (ix < 0 || ix >= coordCount_ || iy < 0 || iy >= coordCount_)
        {
            return -1;
        }
        return groundTileIndices[tileIndex(ix, iy)];
    };
    auto nearestEdgeTileIndex = [&](int ix, int iy)
    {
        int bestIndex = -1;
        int bestDistance = std::numeric_limits<int>::max();
        for (int sourceIndex : edgeTileIndices)
        {
            const auto& tile = groundTiles[sourceIndex];
            const int dx = tile.ix - ix;
            const int dy = tile.iy - iy;
            const int distance = dx * dx + dy * dy;
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestIndex = sourceIndex;
            }
        }
        return bestIndex;
    };
    auto extensionSourceIndex = [&](int ix, int iy)
    {
        const int originalIndex = originalTileIndex(ix, iy);
        if (originalIndex >= 0)
        {
            return originalIndex;
        }

        int sx = std::clamp(ix, 0, coordCount_ - 1);
        int sy = std::clamp(iy, 0, coordCount_ - 1);
        if (iy < 0 && columnFirstValid[sx] >= 0)
        {
            sy = columnFirstValid[sx];
        }
        else if (iy >= coordCount_ && columnLastValid[sx] >= 0)
        {
            sy = columnLastValid[sx];
        }
        if (ix < 0 && rowFirstValid[sy] >= 0)
        {
            sx = rowFirstValid[sy];
        }
        else if (ix >= coordCount_ && rowLastValid[sy] >= 0)
        {
            sx = rowLastValid[sy];
        }

        const int clampedIndex = originalTileIndex(sx, sy);
        if (clampedIndex >= 0)
        {
            return clampedIndex;
        }
        return nearestEdgeTileIndex(ix, iy);
    };

    std::vector<GroundDrawTile> groundDrawTiles;
    if (extendedForPaper)
    {
        // Cover the entire rectangular earth_base texture (including all four outer corners) in painter's order
        // so the Paper 2.5D ground mesh never samples transparent wedges near the rectangle corners.
        const int padX = Scene::TILE_W * 2;
        const int padY = Scene::TILE_H * 4;
        const int uMin = static_cast<int>(std::floor(static_cast<double>(-padX - baseEarthOffsetX) / Scene::TILE_W))
            - coordCount_ - 1;
        const int uMax = static_cast<int>(std::ceil(static_cast<double>(baseEarthTextureW + padX - baseEarthOffsetX) / Scene::TILE_W))
            - coordCount_ + 1;
        const int vMin = static_cast<int>(std::floor(static_cast<double>(-padY - baseEarthOffsetY) / Scene::TILE_H)) - 4;
        const int vMax = static_cast<int>(std::ceil(static_cast<double>(baseEarthTextureH + padY - baseEarthOffsetY) / Scene::TILE_H)) + 2;
        groundDrawTiles.reserve(static_cast<std::size_t>(std::max(1, (vMax - vMin + 1) * ((uMax - uMin) / 2 + 2))));
        for (int v = vMin; v <= vMax; ++v)
        {
            int uStart = uMin;
            if (((uStart ^ v) & 1) != 0)
            {
                ++uStart;
            }
            for (int u = uStart; u <= uMax; u += 2)
            {
                const int ix = (v + u) / 2;
                const int iy = (v - u) / 2;
                const int sourceIndex = extensionSourceIndex(ix, iy);
                if (sourceIndex >= 0)
                {
                    groundDrawTiles.push_back({ sourceIndex, ix, iy });
                }
            }
        }
    }
    else
    {
        groundDrawTiles.reserve(static_cast<std::size_t>(coordCount_ * coordCount_));
        for (int ix = 0; ix < coordCount_; ++ix)
        {
            for (int iy = 0; iy < coordCount_; ++iy)
            {
                const int sourceIndex = extensionSourceIndex(ix, iy);
                if (sourceIndex >= 0)
                {
                    groundDrawTiles.push_back({ sourceIndex, ix, iy });
                }
            }
        }
    }

    if (biome_kit_plan_)
    {
        auto remapPeriodicGround = [](KysChess::BiomeKitSpriteRef ref, int ix, int iy) -> KysChess::BiomeKitSpriteRef
        {
            const int periodic = (ix & 3) + (iy & 3) * 4;
            if (ref.pack == KysChess::BiomeKitPack::SharedNature)
            {
                if (ref.spriteId >= KysChess::NatureKitSprite::kGroundGrassBase
                    && ref.spriteId < KysChess::NatureKitSprite::kGroundGrassBase + 16)
                {
                    return { ref.pack, KysChess::NatureKitSprite::kGroundGrassBase + periodic };
                }
                if (ref.spriteId >= KysChess::NatureKitSprite::kGroundDirtBase
                    && ref.spriteId < KysChess::NatureKitSprite::kGroundDirtBase + 16)
                {
                    return { ref.pack, KysChess::NatureKitSprite::kGroundDirtBase + periodic };
                }
            }
            else if (ref.pack == KysChess::BiomeKitPack::PalaceEstate)
            {
                if (ref.spriteId >= KysChess::PalaceKitSprite::kGroundCourtyardBase
                    && ref.spriteId < KysChess::PalaceKitSprite::kGroundCourtyardBase + 16)
                {
                    return { ref.pack, KysChess::PalaceKitSprite::kGroundCourtyardBase + periodic };
                }
                if (ref.spriteId >= KysChess::PalaceKitSprite::kGroundTerraceBase
                    && ref.spriteId < KysChess::PalaceKitSprite::kGroundTerraceBase + 16)
                {
                    return { ref.pack, KysChess::PalaceKitSprite::kGroundTerraceBase + periodic };
                }
                if (ref.spriteId >= KysChess::PalaceKitSprite::kGroundCarpetBase
                    && ref.spriteId < KysChess::PalaceKitSprite::kGroundCarpetBase + 16)
                {
                    return { ref.pack, KysChess::PalaceKitSprite::kGroundCarpetBase + periodic };
                }
            }
            else if (ref.pack == KysChess::BiomeKitPack::MountainSect)
            {
                if (ref.spriteId >= KysChess::SectKitSprite::kGroundLoamBase
                    && ref.spriteId < KysChess::SectKitSprite::kGroundLoamBase + 16)
                {
                    return { ref.pack, KysChess::SectKitSprite::kGroundLoamBase + periodic };
                }
            }
            else if (ref.pack == KysChess::BiomeKitPack::SnowMountain)
            {
                if (ref.spriteId >= KysChess::SnowKitSprite::kGroundSnowBase
                    && ref.spriteId < KysChess::SnowKitSprite::kGroundSnowBase + 16)
                {
                    return { ref.pack, KysChess::SnowKitSprite::kGroundSnowBase + periodic };
                }
            }
            else if (ref.pack == KysChess::BiomeKitPack::MountainCave)
            {
                if (ref.spriteId >= KysChess::CaveKitSprite::kGroundCaveFloorBase
                    && ref.spriteId < KysChess::CaveKitSprite::kGroundCaveFloorBase + 16)
                {
                    return { ref.pack, KysChess::CaveKitSprite::kGroundCaveFloorBase + periodic };
                }
            }
            return ref;
        };
        TextureManager::RenderInfo info{};
        info.zoom_x = KysChess::kBiomeKitSpriteScale;
        info.zoom_y = KysChess::kBiomeKitSpriteScale;
        for (const auto& drawTile : groundDrawTiles)
        {
            const auto& sourceTile = groundTiles[drawTile.sourceIndex];
            const bool isOriginalCell = (drawTile.ix == sourceTile.ix && drawTile.iy == sourceTile.iy);
            auto* groundTex = isOriginalCell
                ? sourceTile.texture
                : resolveBiomeKitTexture(remapPeriodicGround(sourceTile.kitGround, drawTile.ix, drawTile.iy));
            if (!groundTex)
            {
                groundTex = sourceTile.texture;
            }
            const auto basePosition = positionOnWholeEarth(drawTile.ix, drawTile.iy, renderCenterX, renderCenterY);
            const int drawX = basePosition.x + baseEarthOffsetX;
            const int drawY = basePosition.y + baseEarthOffsetY;
            textureManager->renderTexture(groundTex, drawX, drawY, info);
            if (isOriginalCell && sourceTile.kitOverlay.valid())
            {
                if (auto* overlayTex = resolveBiomeKitTexture(sourceTile.kitOverlay))
                {
                    textureManager->renderTexture(overlayTex, drawX, drawY, info);
                    baked_ground_overlay_cells_[static_cast<std::size_t>(drawTile.ix + drawTile.iy * coordCount_)] = 1;
                }
            }
            if (isOriginalCell && sourceTile.kitSecondaryOverlay.valid())
            {
                if (auto* secondaryTex = resolveBiomeKitTexture(sourceTile.kitSecondaryOverlay))
                {
                    textureManager->renderTexture(secondaryTex, drawX, drawY, info);
                }
            }
        }
        earth_extended_for_paper_ = extendedForPaper;
        engine->resetRenderTarget();
        return;
    }

    auto renderGroundTile = [&](const GroundDrawTile& drawTile)
    {
        const auto& sourceTile = groundTiles[drawTile.sourceIndex];
        auto tex = sourceTile.texture;
        if (!tex)
        {
            return;
        }
        tex->load();
        auto texture = tex->getTexture();
        if (!texture)
        {
            return;
        }
        Engine::setColor(texture, { 255, 255, 255, 255 });
        const auto basePosition = positionOnWholeEarth(drawTile.ix, drawTile.iy, renderCenterX, renderCenterY);
        Rect src = tex->sourceRect();
        Rect dst = { basePosition.x + baseEarthOffsetX, basePosition.y + baseEarthOffsetY, tex->w, tex->h };
        engine->renderTexture(texture, &src, &dst);
    };
    for (const auto& tile : groundDrawTiles)
    {
        renderGroundTile(tile);
    }

    TextureWarpper* overlayTex = nullptr;
    if (KysChess::supportsFullMapEarthCanvas(maxTextureSize, GameUtil::isLegacyBrowser()))
    {
        auto* battleEarthGroup = textureManager->getTextureGroup("battle-earth");
        if (battleEarthGroup->getTextureCount() > 0)
        {
            overlayTex = textureManager->getTexture("battle-earth", battlefieldId_);
        }
    }

    if (overlayTex)
    {
        overlayTex->load();
        auto* texture = overlayTex->getTexture();
        if (texture)
        {
            int textureW = overlayTex->w;
            int textureH = overlayTex->h;
            engine->getTextureSize(texture, textureW, textureH);
            Engine::setColor(texture, { 255, 255, 255, 255 });
            if (textureW > 0 && textureH > 0)
            {
                const int centerX = baseEarthOffsetX - overlayTex->dx;
                const int centerY = baseEarthOffsetY - overlayTex->dy;
                const int rightX = centerX + baseEarthW;
                const int bottomY = centerY + baseEarthH;
                const int leftW = std::max(0, centerX);
                const int topH = std::max(0, centerY);
                const int rightW = std::max(0, baseEarthTextureW - rightX);
                const int bottomH = std::max(0, baseEarthTextureH - bottomY);
                const int stripW = std::clamp(textureW / PAPER_GROUND_EDGE_STRETCH_SOURCE_DIVISOR, 1, textureW);
                const int stripH = std::clamp(textureH / PAPER_GROUND_EDGE_STRETCH_SOURCE_DIVISOR, 1, textureH);
                auto renderTextureRect = [&](Rect source, Rect destination)
                {
                    if (source.w > 0 && source.h > 0 && destination.w > 0 && destination.h > 0)
                    {
                        engine->renderTexture(texture, &source, &destination);
                    }
                };
                renderTextureRect({ 0, 0, textureW, textureH }, { centerX, centerY, baseEarthW, baseEarthH });
                renderTextureRect({ 0, 0, stripW, textureH }, { 0, centerY, leftW, baseEarthH });
                renderTextureRect({ textureW - stripW, 0, stripW, textureH }, { rightX, centerY, rightW, baseEarthH });
                renderTextureRect({ 0, 0, textureW, stripH }, { centerX, 0, baseEarthW, topH });
                renderTextureRect({ 0, textureH - stripH, textureW, stripH }, { centerX, bottomY, baseEarthW, bottomH });
                renderTextureRect({ 0, 0, stripW, stripH }, { 0, 0, leftW, topH });
                renderTextureRect({ textureW - stripW, 0, stripW, stripH }, { rightX, 0, rightW, topH });
                renderTextureRect({ 0, textureH - stripH, stripW, stripH }, { 0, bottomY, leftW, bottomH });
                renderTextureRect({ textureW - stripW, textureH - stripH, stripW, stripH }, { rightX, bottomY, rightW, bottomH });
            }
        }
    }

    earth_extended_for_paper_ = extendedForPaper;
    engine->resetRenderTarget();
}

bool BattleSceneMapState::ensurePaperEarthTexture(int renderCenterX, int renderCenterY)
{
    if (earth_extended_for_paper_ && Engine::getInstance()->getTexture("earth_base"))
    {
        return false;
    }
    makeEarthTexture(renderCenterX, renderCenterY, true);
    return true;
}

bool BattleSceneMapState::ensureClassicEarthTexture(int renderCenterX, int renderCenterY)
{
    if (!earth_extended_for_paper_ && Engine::getInstance()->getTexture("earth_base"))
    {
        return false;
    }
    makeEarthTexture(renderCenterX, renderCenterY, false);
    return true;
}
