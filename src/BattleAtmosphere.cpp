#include "BattleAtmosphere.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KysChess
{

namespace
{

constexpr double kPiD = 3.14159265358979323846;
constexpr double kTwoPiD = 6.28318530717958647692;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTileWF = 36.0f;
constexpr int kGrid = BiomeKitScenePlan::kGridSize;
constexpr float kGridF = static_cast<float>(kGrid);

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

double wrapPositiveD(double v, double span)
{
    if (span <= 0.0)
    {
        return 0.0;
    }
    double r = std::fmod(v, span);
    if (r < 0.0)
    {
        r += span;
    }
    return r;
}

float sinWrapped(double timeSeconds, double rate, double phaseOffset)
{
    const double angle = wrapPositiveD(timeSeconds * rate, kTwoPiD) + phaseOffset;
    return static_cast<float>(std::sin(angle));
}

float cosWrapped(double timeSeconds, double rate, double phaseOffset)
{
    const double angle = wrapPositiveD(timeSeconds * rate, kTwoPiD) + phaseOffset;
    return static_cast<float>(std::cos(angle));
}

// Emits a ground quad from an axis-aligned grid rectangle [gx0, gx1] x [gy0, gy1] clamped strictly to [0, 64]^2.
void pushClampedGridQuad(
    std::vector<BattleGroundQuad>& outQuads,
    float gx0,
    float gx1,
    float gy0,
    float gy1,
    float uStart,
    float uEnd,
    float vStart,
    float vEnd,
    SDL_FColor color,
    bool swapUvAxes = false)
{
    const float cx0 = std::clamp(gx0, 0.0f, kGridF);
    const float cx1 = std::clamp(gx1, 0.0f, kGridF);
    const float cy0 = std::clamp(gy0, 0.0f, kGridF);
    const float cy1 = std::clamp(gy1, 0.0f, kGridF);
    if (cx1 <= cx0 || cy1 <= cy0 || gx1 <= gx0 || gy1 <= gy0)
    {
        return;
    }

    const float tx0 = (cx0 - gx0) / (gx1 - gx0);
    const float tx1 = (cx1 - gx0) / (gx1 - gx0);
    const float ty0 = (cy0 - gy0) / (gy1 - gy0);
    const float ty1 = (cy1 - gy0) / (gy1 - gy0);

    const float ua0 = uStart + (uEnd - uStart) * tx0;
    const float ua1 = uStart + (uEnd - uStart) * tx1;
    const float va0 = vStart + (vEnd - vStart) * ty0;
    const float va1 = vStart + (vEnd - vStart) * ty1;

    // Corners in grid order: (cx0, cy0), (cx1, cy0), (cx1, cy1), (cx0, cy1).
    const std::array<float, 4> gx{ cx0, cx1, cx1, cx0 };
    const std::array<float, 4> gy{ cy0, cy0, cy1, cy1 };
    const std::array<float, 4> cu = swapUvAxes
        ? std::array<float, 4>{ va0, va0, va1, va1 }
        : std::array<float, 4>{ ua0, ua1, ua1, ua0 };
    const std::array<float, 4> cv = swapUvAxes
        ? std::array<float, 4>{ ua0, ua1, ua1, ua0 }
        : std::array<float, 4>{ va0, va0, va1, va1 };

    BattleGroundQuad q{};
    for (std::size_t k = 0; k < 4; ++k)
    {
        q.wx[k] = (-gy[k] + gx[k] + kGridF) * kTileWF;
        q.wy90[k] = (gy[k] + gx[k]) * kTileWF;
        q.u[k] = cu[k];
        q.v[k] = cv[k];
    }
    q.color = color;
    outQuads.push_back(q);
}

bool hasWalkableCavernFloorNear(const BiomeKitScenePlan* plan, int cx, int cy)
{
    if (!plan)
    {
        return true;
    }
    for (int dy = -2; dy <= 2; ++dy)
    {
        for (int dx = -2; dx <= 2; ++dx)
        {
            const int x = cx + dx;
            const int y = cy + dy;
            if (x >= 0 && x < kGrid && y >= 0 && y < kGrid)
            {
                const auto& cell = plan->at(x, y);
                if (!cell.occupied && cell.ground.valid())
                {
                    return true;
                }
            }
        }
    }
    return false;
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

            const float gx = static_cast<float>(x) + 0.5f;
            const float gy = static_cast<float>(y) + 0.5f;

            if (kind == ShadowCasterKind::Tree)
            {
                outShadows.push_back({
                    .gridX = gx + 0.85f,
                    .gridY = gy - 0.05f,
                    .halfGridX = 1.45f,
                    .halfGridY = 1.45f,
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
                    .gridX = gx + 0.65f,
                    .gridY = gy - 0.05f,
                    .halfGridX = 0.95f,
                    .halfGridY = 0.95f,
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
                    .gridX = gx + 0.38f,
                    .gridY = gy - 0.03f,
                    .halfGridX = 0.68f,
                    .halfGridY = 0.68f,
                    .alpha = profile.lowWallShadowAlpha,
                });
            }
        }
    }
}

void BattleAtmosphere::buildCastShadowQuads(
    std::span<const BattleCastShadow> shadows,
    const BattleAtmosphereProfile& profile,
    std::vector<BattleGroundQuad>& outQuads)
{
    outQuads.clear();
    outQuads.reserve(shadows.size());
    for (const auto& s : shadows)
    {
        pushClampedGridQuad(
            outQuads,
            s.gridX - s.halfGridX,
            s.gridX + s.halfGridX,
            s.gridY - s.halfGridY,
            s.gridY + s.halfGridY,
            0.0f, 1.0f, 0.0f, 1.0f,
            toFColor(profile.castShadowColor, s.alpha));
    }
}

void BattleAtmosphere::buildCavernTorchQuads(
    const BiomeKitScenePlan* plan,
    double timeSeconds,
    std::vector<BattleGroundQuad>& outQuads)
{
    outQuads.clear();
    // World-space subterranean torchlight pools anchored to grid cells inside [0, 64] x [0, 64].
    constexpr int kCellStep = 10;
    for (int cy = 0; cy < 6; ++cy)
    {
        for (int cx = 0; cx < 6; ++cx)
        {
            const std::uint32_t seed = static_cast<std::uint32_t>(cx) * 73856093u
                ^ static_cast<std::uint32_t>(cy) * 19349663u ^ 0x51A7C3D9u;
            const float r0 = hash01(seed ^ 0x13579BDFu);
            const float r1 = hash01(seed ^ 0x2468ACE1u);
            const float r2 = hash01(seed ^ 0x9E3779B9u);

            const float gx = 2.0f + (static_cast<float>(cx) + 0.25f + r0 * 0.50f) * static_cast<float>(kCellStep);
            const float gy = 2.0f + (static_cast<float>(cy) + 0.25f + r1 * 0.50f) * static_cast<float>(kCellStep);
            if (!hasWalkableCavernFloorNear(plan, static_cast<int>(gx), static_cast<int>(gy)))
            {
                continue;
            }

            const double phase = static_cast<double>(r2) * kTwoPiD;
            const float flicker = 0.84f
                + 0.10f * sinWrapped(timeSeconds, 5.2, phase)
                + 0.06f * sinWrapped(timeSeconds, 11.7, phase * 1.7);
            const float radiusTiles = (4.8f + r2 * 1.1f) * (0.94f + 0.06f * flicker);
            const auto alpha = static_cast<std::uint8_t>(std::clamp(34.0f * flicker, 0.0f, 255.0f));
            pushClampedGridQuad(
                outQuads,
                gx - radiusTiles,
                gx + radiusTiles,
                gy - radiusTiles,
                gy + radiusTiles,
                0.0f, 1.0f, 0.0f, 1.0f,
                toFColor({ 255, 176, 88, 255 }, alpha));
        }
    }
}

void BattleAtmosphere::buildSunShaftQuads(
    const BattleAtmosphereProfile& profile,
    double timeSeconds,
    std::vector<BattleGroundQuad>& outQuads)
{
    outQuads.clear();
    if (profile.sunShaftCount <= 0 || profile.sunShaftAlpha == 0)
    {
        return;
    }
    // Subdivided diagonal NW->SE ground sunlight bands strictly inside [0, 64] x [0, 64].
    constexpr int kSegments = 8;
    constexpr float kSegStep = kGridF / static_cast<float>(kSegments);
    outQuads.reserve(static_cast<std::size_t>(profile.sunShaftCount * kSegments));

    for (int i = 0; i < profile.sunShaftCount; ++i)
    {
        const float frac = (static_cast<float>(i) + 0.5f) / static_cast<float>(profile.sunShaftCount);
        const float swayTiles = sinWrapped(timeSeconds, 0.22, static_cast<double>(i) * 1.9) * 1.6f;
        const float centerY = 6.0f + frac * 52.0f + swayTiles;
        const float halfY = 4.6f + 1.1f * static_cast<float>(i % 2);
        const float breathe = 0.78f + 0.22f * sinWrapped(timeSeconds, 0.45, static_cast<double>(i) * 2.3);
        const auto alpha = static_cast<std::uint8_t>(
            std::clamp(static_cast<float>(profile.sunShaftAlpha) * breathe, 0.0f, 255.0f));
        const SDL_FColor col = toFColor(profile.sunShaftColor, alpha);

        for (int s = 0; s < kSegments; ++s)
        {
            const float x0 = static_cast<float>(s) * kSegStep;
            const float x1 = x0 + kSegStep;
            const float v0 = static_cast<float>(s) / static_cast<float>(kSegments);
            const float v1 = static_cast<float>(s + 1) / static_cast<float>(kSegments);
            // swapUvAxes = true maps texture U across beam width (Y) and texture V along beam length (X).
            pushClampedGridQuad(
                outQuads,
                x0, x1,
                centerY - halfY, centerY + halfY,
                v0, v1,
                0.0f, 1.0f,
                col,
                true);
        }
    }
}

void BattleAtmosphere::appendClassicGroundQuads(
    std::span<const BattleGroundQuad> quads,
    float baseWorldX,
    float baseWorldY,
    float dstOffsetX,
    float dstOffsetY,
    float viewW,
    float viewH,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    for (const auto& q : quads)
    {
        std::array<SDL_FPoint, 4> pts{};
        float minX = 1e30f;
        float maxX = -1e30f;
        float minY = 1e30f;
        float maxY = -1e30f;
        for (std::size_t k = 0; k < 4; ++k)
        {
            pts[k] = {
                dstOffsetX + (q.wx[k] - baseWorldX),
                dstOffsetY + (q.wy90[k] * 0.5f - baseWorldY),
            };
            minX = std::min(minX, pts[k].x);
            maxX = std::max(maxX, pts[k].x);
            minY = std::min(minY, pts[k].y);
            maxY = std::max(maxY, pts[k].y);
        }
        if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH)
        {
            continue;
        }
        pushQuad(
            vertices, indices,
            pts[0], pts[1], pts[2], pts[3],
            { q.u[0], q.v[0] }, { q.u[1], q.v[1] }, { q.u[2], q.v[2] }, { q.u[3], q.v[3] },
            q.color);
    }
}

void BattleAtmosphere::appendCloudShadowGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    double timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (!profile.enableCloudShadows || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    constexpr double kTileWorldWD = 920.0;
    constexpr double kTileWorldHD = 540.0;
    constexpr float kTileWorldW = static_cast<float>(kTileWorldWD);
    constexpr float kTileWorldH = static_cast<float>(kTileWorldHD);
    const double scrollX = wrapPositiveD(timeSeconds * static_cast<double>(profile.cloudScrollX), kTileWorldWD);
    const double scrollY = wrapPositiveD(timeSeconds * static_cast<double>(profile.cloudScrollY), kTileWorldHD);
    const float offX = static_cast<float>(wrapPositiveD(static_cast<double>(worldOriginX) - scrollX, kTileWorldWD));
    const float offY = static_cast<float>(wrapPositiveD(static_cast<double>(worldOriginY) - scrollY, kTileWorldHD));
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

void BattleAtmosphere::appendWeatherParticleGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    double timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (profile.particleCount <= 0 || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    const float pad = 28.0f;
    const double spanW = static_cast<double>(viewW) + static_cast<double>(pad) * 2.0;
    const double spanH = static_cast<double>(viewH) + static_cast<double>(pad) * 2.0;

    for (int i = 0; i < profile.particleCount; ++i)
    {
        const std::uint32_t seed = static_cast<std::uint32_t>(i + 1) * 2654435761u;
        const float r0 = hash01(seed ^ 0x13579BDFu);
        const float r1 = hash01(seed ^ 0x2468ACE1u);
        const float r2 = hash01(seed ^ 0x9E3779B9u);
        const float r3 = hash01(seed ^ 0xA5A55A5Au);

        double vx = 0.0;
        double vy = 0.0;
        double swayAmp = 0.0;
        double swayFreq = 0.0;
        float size = 4.0f;
        float angle = 0.0f;
        int glyph = 0;
        SDL_Color tint{ 255, 255, 255, 255 };
        std::uint8_t alpha = 140;
        double parallax = 0.45;

        switch (profile.weather)
        {
        case BattleWeatherKind::SnowFlurries:
        {
            const bool nearLayer = (i % 3 == 0);
            vx = nearLayer ? (28.0 + r2 * 20.0) : (14.0 + r2 * 12.0);
            vy = nearLayer ? (48.0 + r3 * 24.0) : (26.0 + r3 * 16.0);
            swayAmp = nearLayer ? 18.0 : 10.0;
            swayFreq = 1.2 + r2 * 1.1;
            size = nearLayer ? (5.5f + r3 * 3.0f) : (3.2f + r3 * 1.8f);
            glyph = nearLayer ? 3 : 0;
            tint = nearLayer ? SDL_Color{ 246, 250, 255, 255 } : SDL_Color{ 218, 232, 248, 255 };
            alpha = nearLayer ? 185 : 135;
            parallax = nearLayer ? 0.65 : 0.35;
            break;
        }
        case BattleWeatherKind::ForestLeaves:
        case BattleWeatherKind::CourtyardMotesAndLeaves:
        {
            const bool isLeaf = (profile.weather == BattleWeatherKind::ForestLeaves) ? (i % 2 == 0) : (i % 3 == 0);
            if (isLeaf)
            {
                vx = 18.0 + r2 * 16.0;
                vy = 14.0 + r3 * 12.0;
                swayAmp = 22.0;
                swayFreq = 1.4 + r2 * 0.9;
                size = 6.2f + r3 * 2.8f;
                angle = static_cast<float>(wrapPositiveD(timeSeconds * (1.2 + r2), kTwoPiD) + r0 * kTwoPiD);
                glyph = (i % 4 == 0) ? 2 : 1;
                tint = (i % 4 == 0) ? SDL_Color{ 238, 198, 128, 255 } : SDL_Color{ 208, 134, 72, 255 };
                alpha = 165;
            }
            else
            {
                vx = 7.0 + r2 * 8.0;
                vy = 2.0 + r3 * 4.0;
                swayAmp = 10.0;
                swayFreq = 0.7 + r2 * 0.6;
                size = 2.8f + r3 * 1.8f;
                glyph = 0;
                tint = { 255, 246, 214, 255 };
                alpha = static_cast<std::uint8_t>(68 + 42 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.8, r1 * kTwoPiD)));
            }
            break;
        }
        case BattleWeatherKind::CavernDust:
            vx = 4.0 + r2 * 5.0;
            vy = -3.0 - r3 * 4.0;
            swayAmp = 8.0;
            swayFreq = 0.6 + r2 * 0.5;
            size = 2.6f + r3 * 2.0f;
            glyph = 0;
            tint = (i % 3 == 0) ? SDL_Color{ 255, 206, 132, 255 } : SDL_Color{ 176, 194, 214, 255 };
            alpha = static_cast<std::uint8_t>(56 + 46 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.4, r0 * kTwoPiD)));
            break;
        case BattleWeatherKind::TempleIncense:
            vx = 5.0 + r2 * 6.0;
            vy = -7.0 - r3 * 6.0;
            swayAmp = 12.0;
            swayFreq = 0.8 + r2 * 0.5;
            size = 3.0f + r3 * 2.2f;
            glyph = 0;
            tint = { 255, 242, 202, 255 };
            alpha = static_cast<std::uint8_t>(64 + 48 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.5, r1 * kTwoPiD)));
            break;
        }

        const double driftX = wrapPositiveD(timeSeconds * vx, spanW);
        const double driftY = wrapPositiveD(timeSeconds * vy, spanH);
        const double rawX = static_cast<double>(r0) * spanW + driftX
            + static_cast<double>(sinWrapped(timeSeconds, swayFreq, r1 * kTwoPiD)) * swayAmp
            - static_cast<double>(worldOriginX) * parallax;
        const double rawY = static_cast<double>(r1) * spanH + driftY
            + static_cast<double>(cosWrapped(timeSeconds, swayFreq * 0.7, r0 * kTwoPiD)) * (swayAmp * 0.35)
            - static_cast<double>(worldOriginY) * parallax;
        const float px = static_cast<float>(wrapPositiveD(rawX, spanW)) - pad;
        const float py = static_cast<float>(wrapPositiveD(rawY, spanH)) - pad;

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
