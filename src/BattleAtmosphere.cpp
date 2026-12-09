#include "BattleAtmosphere.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KysChess
{

namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr int kTileW = 36;
constexpr int kTileH = 18;
constexpr int kGrid = BiomeKitScenePlan::kGridSize;

enum class ShadowCasterKind : std::uint8_t
{
    None,
    LowWall,
    TallWall,
    Tree,
};

ShadowCasterKind classifyShadowCaster(BiomeKitSpriteRef ref)
{
    if (!ref.valid())
    {
        return ShadowCasterKind::None;
    }
    switch (ref.pack)
    {
    case BiomeKitPack::PalaceEstate:
        if ((ref.spriteId >= PalaceKitSprite::kExtWallBase && ref.spriteId <= PalaceKitSprite::kExtWallEwParity1)
            || (ref.spriteId >= PalaceKitSprite::kIntWallBase && ref.spriteId <= PalaceKitSprite::kIntDoorNs)
            || ref.spriteId == PalaceKitSprite::kPaifangBack
            || ref.spriteId == PalaceKitSprite::kPaifangFront)
        {
            return ShadowCasterKind::TallWall;
        }
        if (ref.spriteId >= PalaceKitSprite::kBalustradeBase
            && ref.spriteId <= PalaceKitSprite::kBalustradeEwSpan)
        {
            return ShadowCasterKind::LowWall;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::SharedNature:
        if (ref.spriteId >= NatureKitSprite::kTreePine && ref.spriteId <= NatureKitSprite::kTreeBamboo)
        {
            return ShadowCasterKind::Tree;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::MountainSect:
        if (ref.spriteId >= SectKitSprite::kWhiteWallBase && ref.spriteId < SectKitSprite::kWoodFenceBase)
        {
            return ShadowCasterKind::TallWall;
        }
        if (ref.spriteId >= SectKitSprite::kWoodFenceBase && ref.spriteId < SectKitSprite::kWoodFenceBase + 16)
        {
            return ShadowCasterKind::LowWall;
        }
        if (ref.spriteId == SectKitSprite::kTreeBroadleaf || ref.spriteId == SectKitSprite::kTreeBroadleafFlip)
        {
            return ShadowCasterKind::Tree;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::SnowMountain:
        if (ref.spriteId >= SnowKitSprite::kTreeSpruce && ref.spriteId <= SnowKitSprite::kTreeHemlockFlip)
        {
            return ShadowCasterKind::Tree;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::MountainCave:
        if (ref.spriteId >= CaveKitSprite::kCaveCliffBase && ref.spriteId < CaveKitSprite::kCaveCliffBase + 16)
        {
            return ShadowCasterKind::TallWall;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::None:
        return ShadowCasterKind::None;
    }
    return ShadowCasterKind::None;
}

bool isWallOrSolidRock(BiomeKitSpriteRef ref)
{
    if (!ref.valid())
    {
        return false;
    }
    if (ref.pack == BiomeKitPack::MountainCave
        && ref.spriteId >= CaveKitSprite::kCaveCapBase
        && ref.spriteId < CaveKitSprite::kCaveCliffBase + 16)
    {
        return true;
    }
    const auto kind = classifyShadowCaster(ref);
    return kind == ShadowCasterKind::TallWall || kind == ShadowCasterKind::LowWall;
}

float hash01(std::uint32_t v)
{
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return static_cast<float>(v & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float smoothValueNoise2D(float x, float y, int period, std::uint32_t seed)
{
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);

    auto sample = [&](int gx, int gy) -> float {
        const int wx = ((gx % period) + period) % period;
        const int wy = ((gy % period) + period) % period;
        return hash01(static_cast<std::uint32_t>(wx * 73856093u)
            ^ static_cast<std::uint32_t>(wy * 19349663u) ^ seed);
    };

    const float v00 = sample(x0, y0);
    const float v10 = sample(x0 + 1, y0);
    const float v01 = sample(x0, y0 + 1);
    const float v11 = sample(x0 + 1, y0 + 1);
    const float top = v00 + (v10 - v00) * ux;
    const float bot = v01 + (v11 - v01) * ux;
    return top + (bot - top) * uy;
}

SDL_FColor toFColor(SDL_Color c, std::uint8_t alpha)
{
    return {
        static_cast<float>(c.r) / 255.0f,
        static_cast<float>(c.g) / 255.0f,
        static_cast<float>(c.b) / 255.0f,
        static_cast<float>(alpha) / 255.0f,
    };
}

void pushQuad(
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices,
    SDL_FPoint p0,
    SDL_FPoint p1,
    SDL_FPoint p2,
    SDL_FPoint p3,
    SDL_FPoint uv0,
    SDL_FPoint uv1,
    SDL_FPoint uv2,
    SDL_FPoint uv3,
    SDL_FColor color)
{
    const int base = static_cast<int>(vertices.size());
    vertices.push_back({ p0, color, uv0 });
    vertices.push_back({ p1, color, uv1 });
    vertices.push_back({ p2, color, uv2 });
    vertices.push_back({ p3, color, uv3 });
    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

float wrapPositive(float v, float span)
{
    if (span <= 0.0f)
    {
        return 0.0f;
    }
    float r = std::fmod(v, span);
    if (r < 0.0f)
    {
        r += span;
    }
    return r;
}

}    // namespace

BattleAtmosphereProfile BattleAtmosphere::profileForBattlefield(int battlefieldId)
{
    BattleAtmosphereProfile p;
    switch (battlefieldId)
    {
    case 0:    // Snow Mountain Sect
        p.preset = BattleAtmospherePreset::SnowMountain;
        p.weather = BattleWeatherKind::SnowFlurries;
        p.castShadowColor = { 34, 60, 108, 255 };
        p.tallWallShadowAlpha = 54;
        p.lowWallShadowAlpha = 38;
        p.treeShadowAlpha = 60;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 255, 255, 255 };
        p.cloudShadeColor = { 202, 218, 242, 255 };
        p.cloudScrollX = 22.0f;
        p.cloudScrollY = 9.0f;
        p.sunShaftColor = { 226, 242, 255, 255 };
        p.sunShaftAlpha = 16;
        p.sunShaftCount = 3;
        p.particleCount = 52;
        break;
    case 16:   // Treasure Cavern
        p.preset = BattleAtmospherePreset::TreasureCavern;
        p.weather = BattleWeatherKind::CavernDust;
        p.castShadowColor = { 6, 10, 18, 255 };
        p.tallWallShadowAlpha = 76;
        p.lowWallShadowAlpha = 48;
        p.treeShadowAlpha = 60;
        p.enableCloudShadows = false;
        p.cloudSunColor = { 224, 226, 232, 255 };
        p.cloudShadeColor = { 172, 186, 212, 255 };
        p.enableCavernTorches = true;
        p.sunShaftColor = { 255, 186, 98, 255 };
        p.sunShaftAlpha = 0;
        p.sunShaftCount = 0;
        p.particleCount = 26;
        break;
    case 20:   // Emei Temple Hall
        p.preset = BattleAtmospherePreset::TempleHall;
        p.weather = BattleWeatherKind::TempleIncense;
        p.castShadowColor = { 22, 24, 40, 255 };
        p.tallWallShadowAlpha = 64;
        p.lowWallShadowAlpha = 42;
        p.treeShadowAlpha = 64;
        p.enableCloudShadows = false;
        p.sunShaftColor = { 255, 236, 192, 255 };
        p.sunShaftAlpha = 22;
        p.sunShaftCount = 4;
        p.particleCount = 20;
        break;
    case 4:    // Wood Fence Yard
    case 24:   // Forest Clearing
        p.preset = BattleAtmospherePreset::ForestBreeze;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.castShadowColor = { 16, 28, 42, 255 };
        p.tallWallShadowAlpha = 56;
        p.lowWallShadowAlpha = 40;
        p.treeShadowAlpha = 72;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 252, 244, 255 };
        p.cloudShadeColor = { 202, 212, 226, 255 };
        p.cloudScrollX = 16.0f;
        p.cloudScrollY = 7.0f;
        p.sunShaftColor = { 255, 244, 208, 255 };
        p.sunShaftAlpha = 18;
        p.sunShaftCount = 3;
        p.particleCount = 24;
        break;
    default:   // Sunlit Courtyards & Palace (Fields 5, 8, 10, 21, 23, etc.)
        p.preset = BattleAtmospherePreset::SunlitCourtyard;
        p.weather = BattleWeatherKind::CourtyardMotesAndLeaves;
        p.castShadowColor = { 16, 26, 44, 255 };
        p.tallWallShadowAlpha = 58;
        p.lowWallShadowAlpha = 42;
        p.treeShadowAlpha = 68;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 253, 246, 255 };
        p.cloudShadeColor = { 206, 214, 230, 255 };
        p.cloudScrollX = 14.0f;
        p.cloudScrollY = 6.0f;
        p.sunShaftColor = { 255, 242, 206, 255 };
        p.sunShaftAlpha = 17;
        p.sunShaftCount = 3;
        p.particleCount = 18;
        break;
    }
    return p;
}

void BattleAtmosphere::buildCastShadows(
    const BiomeKitScenePlan& plan,
    const BattleAtmosphereProfile& profile,
    Point cameraCell,
    int viewWidthRegion,
    int viewSumRegion,
    std::vector<BattleCastShadow>& outShadows)
{
    outShadows.clear();
    auto inBounds = [](int x, int y) { return x >= 0 && x < kGrid && y >= 0 && y < kGrid; };
    auto isBlockedNeighbor = [&](int x, int y) {
        return inBounds(x, y) && isWallOrSolidRock(plan.at(x, y).foregroundPrimary);
    };

    for (int sum = -viewSumRegion - 4; sum <= viewSumRegion + 16; ++sum)
    {
        for (int i = -viewWidthRegion - 2; i <= viewWidthRegion + 2; ++i)
        {
            const int x = cameraCell.x + i + (sum / 2);
            const int y = cameraCell.y - i + (sum - sum / 2);
            if (!inBounds(x, y))
            {
                continue;
            }
            const auto& cell = plan.at(x, y);
            const auto kind = classifyShadowCaster(cell.foregroundPrimary);
            if (kind == ShadowCasterKind::None)
            {
                continue;
            }

            // World-space screen projection matching BattleSceneMapState::pos45To90 (with y/2 ground projection).
            const float worldX = static_cast<float>((-y + x + kGrid) * kTileW);
            const float worldY = static_cast<float>((y + x) * kTileH);

            if (kind == ShadowCasterKind::Tree)
            {
                outShadows.push_back({
                    .worldX = worldX + 34.0f,
                    .worldY = worldY + 14.0f,
                    .halfWidth = 54.0f,
                    .halfHeight = 27.0f,
                    .alpha = profile.treeShadowAlpha,
                });
            }
            else if (kind == ShadowCasterKind::TallWall)
            {
                // Cast directional shadow only when the down-right (E or S) side opens onto floor.
                if (isBlockedNeighbor(x + 1, y) && isBlockedNeighbor(x, y + 1))
                {
                    continue;
                }
                outShadows.push_back({
                    .worldX = worldX + 26.0f,
                    .worldY = worldY + 12.0f,
                    .halfWidth = 34.0f,
                    .halfHeight = 18.0f,
                    .alpha = profile.tallWallShadowAlpha,
                });
            }
            else if (kind == ShadowCasterKind::LowWall)
            {
                if (isBlockedNeighbor(x + 1, y) && isBlockedNeighbor(x, y + 1))
                {
                    continue;
                }
                outShadows.push_back({
                    .worldX = worldX + 15.0f,
                    .worldY = worldY + 7.0f,
                    .halfWidth = 24.0f,
                    .halfHeight = 12.0f,
                    .alpha = profile.lowWallShadowAlpha,
                });
            }
        }
    }
}

void BattleAtmosphere::appendCastShadowGeometry(
    std::span<const BattleCastShadow> shadows,
    const BattleAtmosphereProfile& profile,
    float baseWorldX,
    float baseWorldY,
    float dstOffsetX,
    float dstOffsetY,
    float viewW,
    float viewH,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    for (const auto& s : shadows)
    {
        const float sx = dstOffsetX + (s.worldX - baseWorldX);
        const float sy = dstOffsetY + (s.worldY - baseWorldY);
        if (sx + s.halfWidth < 0.0f || sx - s.halfWidth > viewW
            || sy + s.halfHeight < 0.0f || sy - s.halfHeight > viewH)
        {
            continue;
        }
        const SDL_FColor col = toFColor(profile.castShadowColor, s.alpha);
        pushQuad(
            vertices, indices,
            { sx - s.halfWidth, sy - s.halfHeight },
            { sx + s.halfWidth, sy - s.halfHeight },
            { sx + s.halfWidth, sy + s.halfHeight },
            { sx - s.halfWidth, sy + s.halfHeight },
            { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
            col);
    }
}

void BattleAtmosphere::appendCloudShadowGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    float timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (!profile.enableCloudShadows || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    constexpr float kTileWorldW = 920.0f;
    constexpr float kTileWorldH = 540.0f;
    const float offX = wrapPositive(worldOriginX - timeSeconds * profile.cloudScrollX, kTileWorldW);
    const float offY = wrapPositive(worldOriginY - timeSeconds * profile.cloudScrollY, kTileWorldH);
    const SDL_FColor white{ 1.0f, 1.0f, 1.0f, 1.0f };

    for (float y = -offY; y < viewH; y += kTileWorldH)
    {
        for (float x = -offX; x < viewW; x += kTileWorldW)
        {
            pushQuad(
                vertices, indices,
                { x, y },
                { x + kTileWorldW, y },
                { x + kTileWorldW, y + kTileWorldH },
                { x, y + kTileWorldH },
                { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
                white);
        }
    }
}

void BattleAtmosphere::appendSunShaftGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (profile.sunShaftCount <= 0 || profile.sunShaftAlpha == 0 || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    const float slantX = viewH * 0.56f;
    for (int i = 0; i < profile.sunShaftCount; ++i)
    {
        const float frac = (static_cast<float>(i) + 0.35f) / static_cast<float>(profile.sunShaftCount);
        const float sway = std::sin(timeSeconds * 0.22f + static_cast<float>(i) * 1.9f) * 28.0f;
        const float topX = viewW * (0.04f + frac * 0.78f) + sway - slantX * 0.35f;
        const float halfW = viewW * (0.085f + 0.025f * static_cast<float>(i % 2));
        const float breathe = 0.78f + 0.22f * std::sin(timeSeconds * 0.45f + static_cast<float>(i) * 2.3f);
        const auto alpha = static_cast<std::uint8_t>(
            std::clamp(static_cast<float>(profile.sunShaftAlpha) * breathe, 0.0f, 255.0f));
        const SDL_FColor col = toFColor(profile.sunShaftColor, alpha);

        pushQuad(
            vertices, indices,
            { topX - halfW, -20.0f },
            { topX + halfW, -20.0f },
            { topX + slantX + halfW * 1.45f, viewH + 20.0f },
            { topX + slantX - halfW * 1.45f, viewH + 20.0f },
            { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
            col);
    }
}

void BattleAtmosphere::appendCavernTorchGeometry(
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    float timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    // World-space anchored flickering subterranean torchlight pools so panning never snaps.
    constexpr float kCellW = 640.0f;
    constexpr float kCellH = 380.0f;
    constexpr float kMaxRx = 310.0f;
    constexpr float kMaxRy = 195.0f;
    const int minCx = static_cast<int>(std::floor((worldOriginX - kMaxRx) / kCellW));
    const int maxCx = static_cast<int>(std::floor((worldOriginX + viewW + kMaxRx) / kCellW));
    const int minCy = static_cast<int>(std::floor((worldOriginY - kMaxRy) / kCellH));
    const int maxCy = static_cast<int>(std::floor((worldOriginY + viewH + kMaxRy) / kCellH));

    for (int cy = minCy; cy <= maxCy; ++cy)
    {
        for (int cx = minCx; cx <= maxCx; ++cx)
        {
            const std::uint32_t seed = static_cast<std::uint32_t>(cx) * 73856093u
                ^ static_cast<std::uint32_t>(cy) * 19349663u ^ 0x51A7C3D9u;
            const float r0 = hash01(seed ^ 0x13579BDFu);
            const float r1 = hash01(seed ^ 0x2468ACE1u);
            const float r2 = hash01(seed ^ 0x9E3779B9u);

            const float wx = (static_cast<float>(cx) + 0.25f + r0 * 0.50f) * kCellW;
            const float wy = (static_cast<float>(cy) + 0.25f + r1 * 0.50f) * kCellH;
            const float sx = wx - worldOriginX;
            const float sy = wy - worldOriginY;

            const float phase = r2 * kTwoPi;
            const float flicker = 0.84f
                + 0.10f * std::sin(timeSeconds * 5.2f + phase)
                + 0.06f * std::sin(timeSeconds * 11.7f + phase * 1.7f);
            const float rx = (230.0f + r2 * 48.0f) * (0.94f + 0.06f * flicker);
            const float ry = rx * 0.62f;
            if (sx + rx < 0.0f || sx - rx > viewW || sy + ry < 0.0f || sy - ry > viewH)
            {
                continue;
            }
            const auto alpha = static_cast<std::uint8_t>(std::clamp(34.0f * flicker, 0.0f, 255.0f));
            const SDL_FColor col = toFColor({ 255, 176, 88, 255 }, alpha);
            pushQuad(
                vertices, indices,
                { sx - rx, sy - ry },
                { sx + rx, sy - ry },
                { sx + rx, sy + ry },
                { sx - rx, sy + ry },
                { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
                col);
        }
    }
}

void BattleAtmosphere::appendWeatherParticleGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    float timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (profile.particleCount <= 0 || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    const float pad = 28.0f;
    const float spanW = viewW + pad * 2.0f;
    const float spanH = viewH + pad * 2.0f;

    for (int i = 0; i < profile.particleCount; ++i)
    {
        const std::uint32_t seed = static_cast<std::uint32_t>(i + 1) * 2654435761u;
        const float r0 = hash01(seed ^ 0x13579BDFu);
        const float r1 = hash01(seed ^ 0x2468ACE1u);
        const float r2 = hash01(seed ^ 0x9E3779B9u);
        const float r3 = hash01(seed ^ 0xA5A55A5Au);

        float vx = 0.0f;
        float vy = 0.0f;
        float swayAmp = 0.0f;
        float swayFreq = 0.0f;
        float size = 4.0f;
        float angle = 0.0f;
        int glyph = 0;
        SDL_Color tint{ 255, 255, 255, 255 };
        std::uint8_t alpha = 140;
        float parallax = 0.45f;

        switch (profile.weather)
        {
        case BattleWeatherKind::SnowFlurries:
        {
            const bool nearLayer = (i % 3 == 0);
            vx = nearLayer ? (28.0f + r2 * 20.0f) : (14.0f + r2 * 12.0f);
            vy = nearLayer ? (48.0f + r3 * 24.0f) : (26.0f + r3 * 16.0f);
            swayAmp = nearLayer ? 18.0f : 10.0f;
            swayFreq = 1.2f + r2 * 1.1f;
            size = nearLayer ? (5.5f + r3 * 3.0f) : (3.2f + r3 * 1.8f);
            glyph = nearLayer ? 3 : 0;
            tint = nearLayer ? SDL_Color{ 246, 250, 255, 255 } : SDL_Color{ 218, 232, 248, 255 };
            alpha = nearLayer ? 185 : 135;
            parallax = nearLayer ? 0.65f : 0.35f;
            break;
        }
        case BattleWeatherKind::ForestLeaves:
        case BattleWeatherKind::CourtyardMotesAndLeaves:
        {
            const bool isLeaf = (profile.weather == BattleWeatherKind::ForestLeaves) ? (i % 2 == 0) : (i % 3 == 0);
            if (isLeaf)
            {
                vx = 18.0f + r2 * 16.0f;
                vy = 14.0f + r3 * 12.0f;
                swayAmp = 22.0f;
                swayFreq = 1.4f + r2 * 0.9f;
                size = 6.2f + r3 * 2.8f;
                angle = timeSeconds * (1.2f + r2) + r0 * kTwoPi;
                glyph = (i % 4 == 0) ? 2 : 1;
                tint = (i % 4 == 0) ? SDL_Color{ 238, 198, 128, 255 } : SDL_Color{ 208, 134, 72, 255 };
                alpha = 165;
            }
            else
            {
                vx = 7.0f + r2 * 8.0f;
                vy = 2.0f + r3 * 4.0f;
                swayAmp = 10.0f;
                swayFreq = 0.7f + r2 * 0.6f;
                size = 2.8f + r3 * 1.8f;
                glyph = 0;
                tint = { 255, 246, 214, 255 };
                alpha = static_cast<std::uint8_t>(68 + 42 * (0.5f + 0.5f * std::sin(timeSeconds * 1.8f + r1 * kTwoPi)));
            }
            break;
        }
        case BattleWeatherKind::CavernDust:
            vx = 4.0f + r2 * 5.0f;
            vy = -3.0f - r3 * 4.0f;
            swayAmp = 8.0f;
            swayFreq = 0.6f + r2 * 0.5f;
            size = 2.6f + r3 * 2.0f;
            glyph = 0;
            tint = (i % 3 == 0) ? SDL_Color{ 255, 206, 132, 255 } : SDL_Color{ 176, 194, 214, 255 };
            alpha = static_cast<std::uint8_t>(56 + 46 * (0.5f + 0.5f * std::sin(timeSeconds * 1.4f + r0 * kTwoPi)));
            break;
        case BattleWeatherKind::TempleIncense:
            vx = 5.0f + r2 * 6.0f;
            vy = -7.0f - r3 * 6.0f;
            swayAmp = 12.0f;
            swayFreq = 0.8f + r2 * 0.5f;
            size = 3.0f + r3 * 2.2f;
            glyph = 0;
            tint = { 255, 242, 202, 255 };
            alpha = static_cast<std::uint8_t>(64 + 48 * (0.5f + 0.5f * std::sin(timeSeconds * 1.5f + r1 * kTwoPi)));
            break;
        }

        const float rawX = r0 * spanW + timeSeconds * vx + std::sin(timeSeconds * swayFreq + r1 * kTwoPi) * swayAmp
            - worldOriginX * parallax;
        const float rawY = r1 * spanH + timeSeconds * vy + std::cos(timeSeconds * swayFreq * 0.7f + r0 * kTwoPi) * (swayAmp * 0.35f)
            - worldOriginY * parallax;
        const float px = wrapPositive(rawX, spanW) - pad;
        const float py = wrapPositive(rawY, spanH) - pad;

        const float half = size * 0.5f;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        auto rot = [&](float lx, float ly) -> SDL_FPoint {
            return { px + lx * c - ly * s, py + lx * s + ly * c };
        };

        const float u0 = static_cast<float>(glyph) * 0.25f;
        const float u1 = u0 + 0.25f;
        pushQuad(
            vertices, indices,
            rot(-half, -half), rot(half, -half), rot(half, half), rot(-half, half),
            { u0, 0.0f }, { u1, 0.0f }, { u1, 1.0f }, { u0, 1.0f },
            toFColor(tint, alpha));
    }
}

std::vector<std::uint8_t> BattleAtmosphere::generateSoftShadowRgba()
{
    constexpr int S = kShadowTextureSize;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(S * S * 4), 255);
    for (int y = 0; y < S; ++y)
    {
        const float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(S) * 2.0f - 1.0f;
        for (int x = 0; x < S; ++x)
        {
            const float nx = (static_cast<float>(x) + 0.5f) / static_cast<float>(S) * 2.0f - 1.0f;
            const float r = std::hypot(nx, ny);
            const float falloff = std::clamp(1.0f - r, 0.0f, 1.0f);
            const float a = falloff * falloff * (3.0f - 2.0f * falloff);
            const std::size_t offset = static_cast<std::size_t>((y * S + x) * 4);
            rgba[offset + 0] = 255;
            rgba[offset + 1] = 255;
            rgba[offset + 2] = 255;
            rgba[offset + 3] = static_cast<std::uint8_t>(std::round(a * 255.0f));
        }
    }
    return rgba;
}

std::vector<std::uint8_t> BattleAtmosphere::generateCloudShadowRgba(const BattleAtmosphereProfile& profile)
{
    constexpr int S = kCloudTextureSize;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(S * S * 4), 255);
    for (int y = 0; y < S; ++y)
    {
        const float fy = static_cast<float>(y) / static_cast<float>(S);
        for (int x = 0; x < S; ++x)
        {
            const float fx = static_cast<float>(x) / static_cast<float>(S);
            // Seamless multi-octave cloud density on [0, 1] x [0, 1].
            const float n1 = smoothValueNoise2D(fx * 2.0f, fy * 2.0f, 2, 0x11223344u);
            const float n2 = smoothValueNoise2D(fx * 4.0f, fy * 4.0f, 4, 0x55667788u);
            const float n3 = smoothValueNoise2D(fx * 8.0f, fy * 8.0f, 8, 0x99AABBCCu);
            const float fbm = n1 * 0.58f + n2 * 0.30f + n3 * 0.12f;
            // Broad sunlit openings (~60%) with gentle soft cloud shadow bands (~40%).
            const float t = std::clamp((fbm - 0.34f) / 0.34f, 0.0f, 1.0f);
            const float cloud = t * t * (3.0f - 2.0f * t);

            auto lerpChannel = [&](std::uint8_t sunC, std::uint8_t shadeC) -> std::uint8_t {
                const float v = static_cast<float>(sunC) + (static_cast<float>(shadeC) - static_cast<float>(sunC)) * cloud;
                return static_cast<std::uint8_t>(std::clamp(std::round(v), 0.0f, 255.0f));
            };
            const std::size_t offset = static_cast<std::size_t>((y * S + x) * 4);
            rgba[offset + 0] = lerpChannel(profile.cloudSunColor.r, profile.cloudShadeColor.r);
            rgba[offset + 1] = lerpChannel(profile.cloudSunColor.g, profile.cloudShadeColor.g);
            rgba[offset + 2] = lerpChannel(profile.cloudSunColor.b, profile.cloudShadeColor.b);
            rgba[offset + 3] = 255;
        }
    }
    return rgba;
}

std::vector<std::uint8_t> BattleAtmosphere::generateSunShaftRgba()
{
    constexpr int W = kSunShaftTextureW;
    constexpr int H = kSunShaftTextureH;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(W * H * 4), 255);
    for (int y = 0; y < H; ++y)
    {
        const float vy = (static_cast<float>(y) + 0.5f) / static_cast<float>(H);
        const float vertical = std::sin(vy * kPi) * (1.0f - vy * 0.45f);
        for (int x = 0; x < W; ++x)
        {
            const float nx = (static_cast<float>(x) + 0.5f) / static_cast<float>(W) * 2.0f - 1.0f;
            const float radial = std::clamp(1.0f - std::abs(nx), 0.0f, 1.0f);
            const float horizontal = radial * radial * (3.0f - 2.0f * radial);
            const float a = std::clamp(horizontal * vertical, 0.0f, 1.0f);
            const std::size_t offset = static_cast<std::size_t>((y * W + x) * 4);
            rgba[offset + 0] = 255;
            rgba[offset + 1] = 255;
            rgba[offset + 2] = 255;
            rgba[offset + 3] = static_cast<std::uint8_t>(std::round(a * 255.0f));
        }
    }
    return rgba;
}

std::vector<std::uint8_t> BattleAtmosphere::generateWeatherAtlasRgba()
{
    constexpr int W = kWeatherAtlasW;
    constexpr int H = kWeatherAtlasH;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(W * H * 4), 0);

    for (int glyph = 0; glyph < 4; ++glyph)
    {
        for (int y = 0; y < H; ++y)
        {
            const float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(H) * 2.0f - 1.0f;
            for (int x = 0; x < 16; ++x)
            {
                const float nx = (static_cast<float>(x) + 0.5f) / 16.0f * 2.0f - 1.0f;
                float a = 0.0f;
                if (glyph == 0)
                {
                    // Soft glowing circular mote / far snow flake.
                    const float r = std::hypot(nx, ny);
                    const float t = std::clamp(1.0f - r, 0.0f, 1.0f);
                    a = t * t;
                }
                else if (glyph == 1)
                {
                    // Pointed angled leaf silhouette.
                    const float u = nx * 0.85f + ny * 0.45f;
                    const float v = -nx * 0.45f + ny * 0.85f;
                    const float d = std::hypot(u * 1.05f, v * 1.9f);
                    a = std::clamp((0.88f - d) / 0.25f, 0.0f, 1.0f);
                }
                else if (glyph == 2)
                {
                    // Delicate curved petal fleck.
                    const float d = std::hypot(nx * 1.25f, (ny - 0.15f * nx * nx) * 1.65f);
                    a = std::clamp((0.82f - d) / 0.28f, 0.0f, 1.0f);
                }
                else
                {
                    // Crisp soft-edged alpine snow crystal.
                    const float r = std::hypot(nx, ny);
                    const float ang = std::atan2(ny, nx);
                    const float star = 0.72f + 0.18f * std::cos(ang * 6.0f);
                    a = std::clamp((star - r) / 0.34f, 0.0f, 1.0f);
                }
                const int px = glyph * 16 + x;
                const std::size_t offset = static_cast<std::size_t>((y * W + px) * 4);
                rgba[offset + 0] = 255;
                rgba[offset + 1] = 255;
                rgba[offset + 2] = 255;
                rgba[offset + 3] = static_cast<std::uint8_t>(std::round(a * 255.0f));
            }
        }
    }
    return rgba;
}

}    // namespace KysChess
