#include "BattleAtmosphere.h"
#include "Camera.h"
#include "BattleSceneRenderMath.h"
#include "ChessBattleMapCatalog.h"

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
constexpr int kShadeSamples = 4;
constexpr int kShadeStride = kGrid * kShadeSamples + 1;

enum class ShadowCasterKind : std::uint8_t
{
    None,
    LowWall,
    TallWall,
    Tree,
    Prop,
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
        if ((ref.spriteId >= PalaceKitSprite::kBrazier && ref.spriteId <= PalaceKitSprite::kThroneXFront)
            || ref.spriteId == PalaceKitSprite::kStoneLionSw)
        {
            return ShadowCasterKind::Prop;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::SharedNature:
        if ((ref.spriteId >= NatureKitSprite::kTreePine && ref.spriteId <= NatureKitSprite::kTreeBamboo)
            || (ref.spriteId >= NatureKitSprite::kTreeBambooArch && ref.spriteId <= NatureKitSprite::kTreeBambooBushFlip))
        {
            return ShadowCasterKind::Tree;
        }
        if (ref.spriteId == NatureKitSprite::kBoulderGrey
            || ref.spriteId == NatureKitSprite::kBoulderBasin
            || ref.spriteId == NatureKitSprite::kTaihuRock)
        {
            return ShadowCasterKind::Prop;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::MountainSect:
        if ((ref.spriteId >= SectKitSprite::kWhiteWallBase && ref.spriteId < SectKitSprite::kWoodFenceBase)
            || (ref.spriteId >= SectKitSprite::kBambooWallBase && ref.spriteId <= SectKitSprite::kBambooDoorNs))
        {
            return ShadowCasterKind::TallWall;
        }
        if (ref.spriteId >= SectKitSprite::kWoodFenceBase && ref.spriteId < SectKitSprite::kWoodFenceBase + 16)
        {
            return ShadowCasterKind::LowWall;
        }
        if (ref.spriteId == SectKitSprite::kTreeBroadleaf
            || ref.spriteId == SectKitSprite::kTreeBroadleafFlip
            || ref.spriteId == SectKitSprite::kTreeGinkgo
            || ref.spriteId == SectKitSprite::kTreeGinkgoFlip)
        {
            return ShadowCasterKind::Tree;
        }
        if ((ref.spriteId >= SectKitSprite::kCottageBed && ref.spriteId <= SectKitSprite::kSuXinghe)
            || ref.spriteId == SectKitSprite::kBronzeCauldron
            || ref.spriteId == SectKitSprite::kWarBanner
            || ref.spriteId == SectKitSprite::kWarBannerFlip
            || ref.spriteId == SectKitSprite::kTrainingDummy)
        {
            return ShadowCasterKind::Prop;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::SnowMountain:
        if (ref.spriteId >= SnowKitSprite::kTreeSpruce && ref.spriteId <= SnowKitSprite::kTreeHemlockFlip)
        {
            return ShadowCasterKind::Tree;
        }
        if (ref.spriteId >= SnowKitSprite::kBoulderLarge && ref.spriteId <= SnowKitSprite::kBoulderSmall)
        {
            return ShadowCasterKind::Prop;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::MountainCave:
        if (ref.spriteId >= CaveKitSprite::kCaveCliffBase && ref.spriteId < CaveKitSprite::kCaveCliffBase + 16)
        {
            return ShadowCasterKind::TallWall;
        }
        return ShadowCasterKind::None;
    case BiomeKitPack::ChessHubs:
        return (ref.spriteId >= 0 && ref.spriteId <= ChessHubKitSprite::kSanctumAltar)
            ? ShadowCasterKind::Prop
            : ShadowCasterKind::None;
    case BiomeKitPack::Riverside:
        return ref.spriteId >= RiversideKitSprite::kShorePropBase && ref.spriteId < RiversideKitSprite::kShorePropBase + 4
            ? ShadowCasterKind::Prop : ShadowCasterKind::None;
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

constexpr float kRadialU0 = 0.5f / 128.0f;
constexpr float kRadialU1 = 61.5f / 128.0f;
// Place the feet inside the opaque core of the radial ellipse while retaining its full projected length.
constexpr float kRadialBehindFeet = 0.28f;
constexpr float kSilhouetteTipAlpha = 0.55f;

float relativeOpacity(std::uint8_t alpha, const BattleAtmosphereProfile& profile)
{
    // The final multiply already contains the tall-wall strength and sunlight factor.
    return std::min(1.0f, float(alpha) / std::max(1, int(profile.tallWallShadowAlpha)));
}

float wallCoverage(float t)
{
    const float aoCore = std::pow(std::clamp(1.0f - t / 0.22f, 0.0f, 1.0f), 1.5f);
    const float pen = std::clamp((1.0f - t) / 0.35f, 0.0f, 1.0f);
    const float body = pen * pen * (3.0f - 2.0f * pen) * (1.0f - 0.18f * t);
    return 0.28f * aoCore + 0.72f * body;
}

SDL_FPoint radialShadowRight(SDL_FPoint ray)
{
    const float length = std::hypot(ray.x, ray.y);
    if (length < 1e-4f) return { 1.0f, 0.0f };
    return { -ray.y / length, ray.x / length };
}

// The smaller altitude of the projected parallelogram controls its pixel coverage.
// Blend in the soft radial canopy/body shadow before tall tree silhouettes collapse into thin ribbons,
// while preserving the crisp 3..9.5 px transition range for character-sized casters.
float silhouetteLayerWeight(SDL_FPoint ray, SDL_FPoint right, float width, float height, bool radial)
{
    const float rayLen = std::max(0.01f, std::hypot(ray.x, ray.y));
    const float cross = std::abs(right.x * ray.y - right.y * ray.x);
    const float thickness = cross * std::min(height, width / rayLen);
    const float minSpan = std::min(width, height);
    const float fullThickness = std::max(9.0f, minSpan * 0.16f);
    const float t = std::clamp((thickness - 3.0f) / std::max(6.0f, fullThickness - 3.0f), 0.0f, 1.0f);
    // The mask accumulates with MAX, so one layer must stay at full weight.
    return std::min(1.0f, 2.0f * (radial ? 1.0f - t : t));
}

SDL_Color shadowColorAtElevation(const BattleAtmosphereProfile& profile)
{
    const float warmth = (75.0f - profile.sun.elevationDegrees()) / 55.0f;
    const float targetR = profile.castShadowColor.r + 16.0f * warmth;
    const float targetG = static_cast<float>(profile.castShadowColor.g);
    const float targetB = std::min(255.0f, static_cast<float>(profile.castShadowColor.b) + 22.0f - 10.0f * warmth);
    auto channel = [](float value) { return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L)); };
    return { channel(targetR), channel(targetG), channel(targetB), 255 };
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
    SDL_FColor color)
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
    const std::array<float, 4> cu{ ua0, ua1, ua1, ua0 };
    const std::array<float, 4> cv{ va0, va0, va1, va1 };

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

struct GridClipVertex
{
    float gx{};
    float gy{};
    float u{};
    float v{};
};

void appendClippedGridQuad(std::array<GridClipVertex, 8> polyA, SDL_FColor col, std::vector<BattleGroundQuad>& outQuads)
{
    std::array<GridClipVertex, 8> polyB{};
    auto clipAgainstPlane = [](auto signedDist,
                               const std::array<GridClipVertex, 8>& src,
                               std::size_t srcCount,
                               std::array<GridClipVertex, 8>& dst) -> std::size_t {
        if (srcCount < 3)
        {
            return 0;
        }
        std::size_t dstCount = 0;
        for (std::size_t i = 0; i < srcCount; ++i)
        {
            const auto& a = src[i];
            const auto& b = src[(i + 1) % srcCount];
            const float da = signedDist(a);
            const float db = signedDist(b);
            const bool aIn = da >= 0.0f;
            const bool bIn = db >= 0.0f;
            if (aIn)
            {
                dst[dstCount++] = a;
            }
            // Skip emitting a duplicate vertex when either endpoint already sits on the clip plane.
            if (aIn != bIn && da != 0.0f && db != 0.0f)
            {
                const float denom = da - db;
                const float t = (std::abs(denom) > 1e-12f) ? std::clamp(da / denom, 0.0f, 1.0f) : 0.0f;
                dst[dstCount++] = GridClipVertex{
                    a.gx + (b.gx - a.gx) * t,
                    a.gy + (b.gy - a.gy) * t,
                    a.u + (b.u - a.u) * t,
                    a.v + (b.v - a.v) * t,
                };
            }
        }
        return dstCount;
    };

    std::size_t polyCount = 4;
    polyCount = clipAgainstPlane([](const GridClipVertex& v) { return v.gx; }, polyA, polyCount, polyB);
    polyCount = clipAgainstPlane([](const GridClipVertex& v) { return kGridF - v.gx; }, polyB, polyCount, polyA);
    polyCount = clipAgainstPlane([](const GridClipVertex& v) { return v.gy; }, polyA, polyCount, polyB);
    polyCount = clipAgainstPlane([](const GridClipVertex& v) { return kGridF - v.gy; }, polyB, polyCount, polyA);

    float twiceArea = 0.0f;
    for (std::size_t i = 1; i + 1 < polyCount; ++i)
    {
        const float ax = polyA[i].gx - polyA[0].gx;
        const float ay = polyA[i].gy - polyA[0].gy;
        const float bx = polyA[i + 1].gx - polyA[0].gx;
        const float by = polyA[i + 1].gy - polyA[0].gy;
        twiceArea += std::abs(ax * by - ay * bx);
    }
    if (polyCount >= 3 && twiceArea > 1e-6f)
    {
        for (std::size_t i = 1; i + 1 < polyCount; i += 2)
        {
            const std::array<std::size_t, 4> idx{
                0,
                i,
                i + 1,
                (i + 2 < polyCount) ? (i + 2) : (i + 1),
            };
            BattleGroundQuad q{};
            for (std::size_t k = 0; k < 4; ++k)
            {
                const auto& v = polyA[idx[k]];
                q.wx[k] = (-v.gy + v.gx + kGridF) * kTileWF;
                q.wy90[k] = (v.gy + v.gx) * kTileWF;
                q.u[k] = v.u;
                q.v[k] = v.v;
            }
            q.color = col;
            outQuads.push_back(q);
        }
    }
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

BattleSunLight::BattleSunLight(float azimuthDegrees, float elevationDegrees)
    : elevation_(std::clamp(elevationDegrees, 20.0f, 75.0f))
{
    const float az = std::remainder(azimuthDegrees, 360.0f) * kPi / 180.0f;
    const float el = elevation_ * kPi / 180.0f;
    direction_ = { std::cos(az) * std::cos(el), std::sin(az) * std::cos(el), std::sin(el) };
}

SDL_FPoint BattleSunLight::worldShadowPerZ() const
{
    return { -direction_.x / direction_.z, -direction_.y / direction_.z };
}

SDL_FPoint BattleSunLight::classicShadowPerZ() const
{
    const auto world = worldShadowPerZ();
    return { world.x, world.y * 0.5f };
}

SDL_FPoint BattleSunLight::gridShadow(float height) const
{
    const auto world = worldShadowPerZ();
    // Invert wx = 36 * (gx - gy), wy90 = 36 * (gx + gy).
    auto component = [height](float value) {
        return std::abs(value) < 1e-6f ? 0.0f : height * value / (2.0f * kTileWF);
    };
    return { component(world.y + world.x), component(world.y - world.x) };
}

std::array<int, 3> BattleSunLight::directionKey() const
{
    auto quantize = [](float value) { return static_cast<int>(std::lround(value * 4096.0f)); };
    return { quantize(direction_.x), quantize(direction_.y), quantize(direction_.z) };
}

BattleAtmosphereProfile applyThemeAtmosphere(
    BattleAtmosphereProfile p,
    BiomeThemeOverride theme,
    bool milestone)
{
    // A seasonal skin must not put open sky, snow or rain inside a cave.
    if (p.preset == BattleAtmospherePreset::TreasureCavern && theme != BiomeThemeOverride::SanctumGauntlet)
        return p;
    switch (theme)
    {
    case BiomeThemeOverride::SpringBamboo:
        p.sun = { 215.0f, 44.0f };
        p.preset = BattleAtmospherePreset::BambooHermitage;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.cloudSunColor = { 255, 253, 244, 255 };
        p.cloudShadeColor = { 186, 204, 214, 255 };
        p.sunShaftColor = { 252, 246, 206, 255 };
        p.particleCount = 24;
        break;
    case BiomeThemeOverride::JiangnanRiverside:
        p.sun = { 213.0f, 40.0f };
        p.preset = BattleAtmospherePreset::MistyMountainRain;
        p.weather = BattleWeatherKind::MountainMistRain;
        p.cloudSunColor = { 244, 252, 250, 255 };
        p.cloudShadeColor = { 174, 196, 208, 255 };
        p.sunShaftColor = { 222, 244, 246, 255 };
        p.particleCount = 34;
        break;
    case BiomeThemeOverride::SongshanAutumn:
        p.sun = { 211.0f, 30.0f };
        p.preset = BattleAtmospherePreset::SunsetRidge;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.castShadowColor = { 30, 18, 36, 255 };
        p.cloudSunColor = { 255, 242, 216, 255 };
        p.cloudShadeColor = { 202, 180, 186, 255 };
        p.sunShaftColor = { 255, 210, 146, 255 };
        p.sunShaftAlpha = 28;
        p.particleCount = 38;
        break;
    case BiomeThemeOverride::SnowPeak:
        p.sun = { 217.0f, 45.0f };
        p.preset = BattleAtmospherePreset::SnowMountain;
        p.weather = BattleWeatherKind::SnowFlurries;
        p.castShadowColor = { 24, 46, 92, 255 };
        p.cloudSunColor = { 255, 255, 255, 255 };
        p.cloudShadeColor = { 188, 208, 238, 255 };
        p.sunShaftColor = { 222, 240, 255, 255 };
        p.particleCount = 52;
        break;
    case BiomeThemeOverride::PalaceFinale:
        p.sun = { 210.0f, 27.0f };
        p.preset = BattleAtmospherePreset::SunsetRidge;
        p.weather = BattleWeatherKind::TempleIncense;
        p.castShadowColor = { 34, 14, 28, 255 };
        p.cloudSunColor = { 255, 234, 204, 255 };
        p.cloudShadeColor = { 196, 162, 178, 255 };
        p.sunShaftColor = { 255, 192, 128, 255 };
        p.sunShaftAlpha = 34;
        p.aerialRayAlpha = 28;
        p.particleCount = 36;
        break;
    case BiomeThemeOverride::SanctumGauntlet:
        p = BattleAtmosphere::profileForBattlefield(16);
        p.castShadowColor = { 20, 12, 32, 255 };
        p.particleCount = 42;
        break;
    case BiomeThemeOverride::None:
        break;
    }

    if (milestone && !p.enableCavernTorches)
    {
        p.sun = { 211.0f, std::min(p.sun.elevationDegrees(), 29.0f) };
        p.sunShaftColor = { 255, 196, 132, 255 };
        p.sunShaftAlpha = static_cast<std::uint8_t>(std::min(255, static_cast<int>(p.sunShaftAlpha) + 10));
        p.cloudSunColor = { 255, 232, 202, 255 };
    }
    return p;
}

BattleAtmosphereProfile BattleAtmosphere::profileForBattlefield(
    const ChessBattlefieldDefinition& battlefield,
    BiomeThemeOverride theme,
    bool milestone)
{
    BattleAtmosphereProfile p;
    switch (battlefield.biomeArchetype)
    {
    case ChessBattlefieldBiomeArchetype::MountainCave:
        p = profileForBattlefield(16);
        break;
    case ChessBattlefieldBiomeArchetype::PalaceCourtyard:
        p = profileForBattlefield(23);
        break;
    case ChessBattlefieldBiomeArchetype::Auto:
        p = profileForBattlefield(battlefield.id);
        break;
    }
    return applyThemeAtmosphere(p, theme, milestone);
}

BattleAtmosphereProfile BattleAtmosphere::profileForBattlefield(int battlefieldId)
{
    BattleAtmosphereProfile p;
    switch (battlefieldId)
    {
    case 0:    // Snow Mountain Sect — brisk alpine snow flurries + icy drifting clouds
        p.sun = { 217, 45 };
        p.preset = BattleAtmospherePreset::SnowMountain;
        p.weather = BattleWeatherKind::SnowFlurries;
        p.castShadowColor = { 24, 46, 92, 255 };
        p.tallWallShadowAlpha = 132;
        p.lowWallShadowAlpha = 94;
        p.treeShadowAlpha = 124;
        p.propShadowAlpha = 104;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 255, 255, 255 };
        p.cloudShadeColor = { 188, 208, 238, 255 };
        p.cloudScrollX = 26.0f;
        p.cloudScrollY = 11.0f;
        p.sunShaftColor = { 222, 240, 255, 255 };
        p.sunShaftAlpha = 20;
        p.sunShaftCount = 3;
        p.aerialRayAlpha = 22;
        p.aerialRayCount = 4;
        p.particleCount = 52;
        break;
    case 5:    // Kongtong Whitewall — cool misty mountain courtyard with intermittent light drizzle
        p.sun = { 213, 40 };
        p.preset = BattleAtmospherePreset::MistyMountainRain;
        p.weather = BattleWeatherKind::MountainMistRain;
        p.castShadowColor = { 16, 26, 46, 255 };
        p.tallWallShadowAlpha = 132;
        p.lowWallShadowAlpha = 94;
        p.treeShadowAlpha = 120;
        p.propShadowAlpha = 104;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 244, 250, 255, 255 };
        p.cloudShadeColor = { 174, 190, 214, 255 };
        p.cloudScrollX = 22.0f;
        p.cloudScrollY = 9.0f;
        p.sunShaftColor = { 218, 238, 252, 255 };
        p.sunShaftAlpha = 18;
        p.sunShaftCount = 3;
        p.aerialRayAlpha = 20;
        p.aerialRayCount = 3;
        p.particleCount = 44;
        break;
    case 10:   // Taishan Sect — warm golden-dusk mountain ridge with sweeping clouds
        p.sun = { 211, 29 };
        p.preset = BattleAtmospherePreset::SunsetRidge;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.castShadowColor = { 24, 14, 38, 255 };
        p.tallWallShadowAlpha = 152;
        p.lowWallShadowAlpha = 108;
        p.treeShadowAlpha = 138;
        p.propShadowAlpha = 116;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 240, 218, 255 };
        p.cloudShadeColor = { 196, 174, 198, 255 };
        p.cloudScrollX = 24.0f;
        p.cloudScrollY = 10.0f;
        p.sunShaftColor = { 255, 206, 142, 255 };
        p.sunShaftAlpha = 28;
        p.sunShaftCount = 4;
        p.aerialRayAlpha = 32;
        p.aerialRayCount = 4;
        p.particleCount = 26;
        break;
    case 16:   // Treasure Cavern — warm flickering torch pools + cavern dust
        p.sun = { 214, 42 };
        p.preset = BattleAtmospherePreset::TreasureCavern;
        p.weather = BattleWeatherKind::CavernDust;
        p.castShadowColor = { 6, 10, 18, 255 };
        // Keep a weak directional fill for the rock silhouettes, not an outdoor key light.
        p.tallWallShadowAlpha = 76;
        p.lowWallShadowAlpha = 52;
        p.treeShadowAlpha = 60;
        p.propShadowAlpha = 58;
        p.enableCloudShadows = false;
        p.cloudSunColor = { 224, 226, 232, 255 };
        p.cloudShadeColor = { 172, 186, 212, 255 };
        p.enableCavernTorches = true;
        p.sunShaftColor = { 255, 186, 98, 255 };
        p.sunShaftAlpha = 0;
        p.sunShaftCount = 0;
        p.aerialRayAlpha = 0;
        p.aerialRayCount = 0;
        p.enableDynamicWeatherCycle = false;
        p.particleCount = 26;
        break;
    case 20:   // Emei Temple Hall — interior clerestory sunbeams + rising incense
        p.sun = { 216, 46 };
        p.preset = BattleAtmospherePreset::TempleHall;
        p.weather = BattleWeatherKind::TempleIncense;
        p.castShadowColor = { 14, 16, 32, 255 };
        p.tallWallShadowAlpha = 148;
        p.lowWallShadowAlpha = 104;
        p.treeShadowAlpha = 130;
        p.propShadowAlpha = 118;
        p.enableCloudShadows = false;
        p.sunShaftColor = { 255, 236, 192, 255 };
        p.sunShaftAlpha = 26;
        p.sunShaftCount = 4;
        p.aerialRayAlpha = 28;
        p.aerialRayCount = 4;
        p.enableDynamicWeatherCycle = false;
        p.particleCount = 22;
        break;
    case 4:    // Wood Fence Yard — warm autumn courtyard breeze
    case 24:   // Forest Clearing — deep sunlit dappled woods
    case ChessRiversideMap::BattlefieldId:
        p.sun = { 213, 40 };
        p.preset = BattleAtmospherePreset::ForestBreeze;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.castShadowColor = { 12, 20, 34, 255 };
        p.tallWallShadowAlpha = 144;
        p.lowWallShadowAlpha = 102;
        p.treeShadowAlpha = 136;
        p.propShadowAlpha = 114;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 252, 244, 255 };
        p.cloudShadeColor = { 184, 198, 216, 255 };
        p.cloudScrollX = 18.0f;
        p.cloudScrollY = 8.0f;
        p.sunShaftColor = { 255, 244, 204, 255 };
        p.sunShaftAlpha = (battlefieldId == 24) ? 28 : 24;
        p.sunShaftCount = (battlefieldId == 24) ? 4 : 3;
        p.aerialRayAlpha = (battlefieldId == 24) ? 32 : 26;
        p.aerialRayCount = (battlefieldId == 24) ? 5 : 4;
        p.particleCount = 28;
        break;
    default:   // Sunlit Courtyards & Palace (Fields 8, 21, 23, etc.)
        p.preset = BattleAtmospherePreset::SunlitCourtyard;
        p.weather = (battlefieldId == 8) ? BattleWeatherKind::TempleIncense : BattleWeatherKind::CourtyardMotesAndLeaves;
        p.castShadowColor = { 12, 20, 36, 255 };
        p.tallWallShadowAlpha = 146;
        p.lowWallShadowAlpha = 104;
        p.treeShadowAlpha = 134;
        p.propShadowAlpha = 116;
        p.enableCloudShadows = true;
        p.cloudSunColor = { 255, 253, 246, 255 };
        p.cloudShadeColor = { 188, 198, 218, 255 };
        p.cloudScrollX = 16.0f;
        p.cloudScrollY = 7.0f;
        p.sunShaftColor = (battlefieldId == 8) ? SDL_Color{ 255, 234, 186, 255 } : SDL_Color{ 255, 242, 206, 255 };
        p.sunShaftAlpha = (battlefieldId == 8) ? 26 : 22;
        p.sunShaftCount = 3;
        p.aerialRayAlpha = (battlefieldId == 8) ? 30 : 24;
        p.aerialRayCount = 4;
        p.particleCount = (battlefieldId == 8) ? 24 : 20;
        break;
    }
    return p;
}

BattleAtmosphereProfile BattleAtmosphere::profileForSubMap(
    int submapId,
    BiomeThemeOverride theme,
    bool milestone)
{
    BattleAtmosphereProfile p = profileForBattlefield(24);
    if (submapId == 53)
    {
        p.sun = { 215, 44 };
        p.preset = BattleAtmospherePreset::BambooHermitage;
        p.weather = BattleWeatherKind::ForestLeaves;
        p.cloudSunColor = { 255, 253, 244, 255 };
        p.cloudShadeColor = { 186, 204, 214, 255 };
        p.cloudScrollX = 14.0f;
        p.cloudScrollY = 6.0f;
        p.sunShaftColor = { 252, 246, 206, 255 };
        p.sunShaftAlpha = 22;
        p.sunShaftCount = 3;
        p.aerialRayAlpha = 26;
        p.aerialRayCount = 4;
        p.particleCount = 22;
    }
    return applyThemeAtmosphere(p, theme, milestone);
}

BattleAtmosphereDynamicState BattleAtmosphere::evaluateDynamicState(
    const BattleAtmosphereProfile& profile,
    double timeSeconds)
{
    BattleAtmosphereDynamicState state{};
    if (!profile.enableDynamicWeatherCycle)
    {
        state.sunlightFactor = 1.0f;
        state.cloudCover = 0.0f;
        state.windGust = 1.0f;
        state.rainIntensity = 0.0f;
        return state;
    }

    // Smooth multi-frequency cloud/sunshine cycle (~38s primary wave, ~67s secondary modulation) with zero clock jumps.
    const float cloudWave = 0.5f
        + 0.34f * sinWrapped(timeSeconds, 0.165, 0.4)
        + 0.16f * sinWrapped(timeSeconds, 0.094, 2.1);
    state.cloudCover = std::clamp(cloudWave, 0.0f, 1.0f);

    // Passing clouds dim sunbeams and soften cast shadows; sunlit clearings sharpen both visibly.
    state.sunlightFactor = std::clamp(1.22f - 0.72f * state.cloudCover, 0.45f, 1.22f);

    // Periodic wind gusts accelerate drifting leaves, snow flurries, and rain streaks.
    // Exact product-to-sum analytical antiderivative keeps particle advection C-infinity smooth even past 10 hours.
    constexpr double kGustW1 = 0.28;
    constexpr double kGustP1 = 1.1;
    constexpr double kGustW2 = 0.13;
    constexpr double kGustP2 = 0.7;
    const float gustWave = 0.5f + 0.5f * sinWrapped(timeSeconds, kGustW1, kGustP1)
        * (0.65f + 0.35f * cosWrapped(timeSeconds, kGustW2, kGustP2));
    state.windGust = 0.72f + 1.08f * gustWave;
    state.windDisplacement = static_cast<float>(-0.54 * (
        (0.65 / kGustW1) * static_cast<double>(cosWrapped(timeSeconds, kGustW1, kGustP1))
        + (0.175 / (kGustW1 + kGustW2)) * static_cast<double>(cosWrapped(timeSeconds, kGustW1 + kGustW2, kGustP1 + kGustP2))
        + (0.175 / (kGustW1 - kGustW2)) * static_cast<double>(cosWrapped(timeSeconds, kGustW1 - kGustW2, kGustP1 - kGustP2))));

    if (profile.weather == BattleWeatherKind::MountainMistRain)
    {
        // Showers wax and wane as cloud cover deepens (peaks during overcast spells, clears to mist in sunbreaks).
        const float rawRain = std::clamp((state.cloudCover - 0.28f) / 0.52f, 0.0f, 1.0f);
        state.rainIntensity = rawRain * rawRain * (3.0f - 2.0f * rawRain);
    }
    return state;
}

SDL_Color BattleAtmosphere::computeDynamicShadowTint(
    const BattleAtmosphereProfile& profile,
    float sunlightFactor)
{
    const float clampedSun = std::clamp(sunlightFactor, 0.45f, 1.22f);
    // Luminous cool slate-indigo multiply (~44% in clear sun, softening under clouds) preserving crisp ground grain.
    const float baseStrength = std::clamp(
        (static_cast<float>(profile.tallWallShadowAlpha) / 255.0f) * 0.78f * clampedSun,
        0.16f,
        0.48f);
    const auto target = shadowColorAtElevation(profile);
    auto lerpU8 = [baseStrength](float target) -> std::uint8_t {
        const float v = 255.0f * (1.0f - baseStrength) + target * baseStrength;
        return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    };
    return { lerpU8(target.r), lerpU8(target.g), lerpU8(target.b), 255 };
}

float BattleAtmosphere::silhouetteOpacity(BiomeKitSpriteRef ref, const BattleAtmosphereProfile& profile)
{
    const auto kind = classifyShadowCaster(ref);
    if (kind == ShadowCasterKind::Tree) return relativeOpacity(profile.treeShadowAlpha, profile);
    if (kind == ShadowCasterKind::Prop) return relativeOpacity(profile.propShadowAlpha, profile);
    return 0.0f;
}

void BattleAtmosphere::buildCastShadows(
    const BiomeKitScenePlan& plan,
    const BattleAtmosphereProfile& profile,
    Point cameraCell,
    int viewWidthRegion,
    int viewSumRegion,
    std::vector<BattleCastShadow>& outShadows,
    std::span<const std::int16_t> buildingHeights,
    int heightPixelScale,
    BattleShadowLayout layout)
{
    outShadows.clear();
    auto inBounds = [](int x, int y) { return x >= 0 && x < kGrid && y >= 0 && y < kGrid; };
    auto isBlockedNeighbor = [&](int x, int y) {
        return inBounds(x, y) && isWallOrSolidRock(plan.at(x, y).foregroundPrimary);
    };
    auto isCaveRockAt = [&](int x, int y) {
        if (!inBounds(x, y)) return false;
        const auto ref = plan.at(x, y).foregroundPrimary;
        return ref.pack == BiomeKitPack::MountainCave
            && ref.spriteId >= CaveKitSprite::kCaveCapBase
            && ref.spriteId < CaveKitSprite::kCaveCliffBase + 16;
    };
    auto isRegularTallWallAt = [&](int x, int y) {
        if (!inBounds(x, y)) return false;
        const auto ref = plan.at(x, y).foregroundPrimary;
        return ref.pack != BiomeKitPack::MountainCave
            && classifyShadowCaster(ref) == ShadowCasterKind::TallWall;
    };
    struct BlockerRect
    {
        float x0{};
        float y0{};
        float x1{};
        float y1{};
    };
    auto wallFootprint = [&](int x, int y, bool tall) {
        const bool cave = isCaveRockAt(x, y);
        const bool cross = layout == BattleShadowLayout::ClassicIsometric && !cave;
        const float hw = cross ? (tall ? 0.22f : 0.14f) : 0.5f;
        const float offset = layout == BattleShadowLayout::Paper25D && !cave ? 0.5f : 0.0f;
        const float cx = x + offset, cy = y + offset;
        auto reach = [&](int dx, int dy) { return cross && isBlockedNeighbor(x + dx, y + dy) ? 0.5f : hw; };
        return std::array{
            BlockerRect{ cx - reach(-1, 0), cy - hw, cx + reach(1, 0), cy + hw },
            BlockerRect{ cx - hw, cy - reach(0, -1), cx + hw, cy + reach(0, 1) }
        };
    };
    // Exact Minkowski slab test: returns the maximum uniform fraction s in [0..1] such that sweeping
    // axis-aligned segment [segX0..segX1] x [segY0..segY1] by t * (dx, dy) for t in [0..s] stays strictly
    // outside the open interior of every tall blocker rectangle in the reachable neighborhood.
    std::vector<BlockerRect> nearbyBlockers;
    nearbyBlockers.reserve(24);
    auto collectNearbyBlockers = [&](int originX, int originY, SDL_FPoint ray) {
        nearbyBlockers.clear();
        // A cell footprint can reach one tile past its origin (Paper walls).
        const int minX = originX - 1 + static_cast<int>(std::floor(std::min(0.0f, ray.x)));
        const int maxX = originX + 1 + static_cast<int>(std::ceil(std::max(0.0f, ray.x)));
        const int minY = originY - 1 + static_cast<int>(std::floor(std::min(0.0f, ray.y)));
        const int maxY = originY + 1 + static_cast<int>(std::ceil(std::max(0.0f, ray.y)));
        for (int cy = minY; cy <= maxY; ++cy)
        {
            for (int cx = minX; cx <= maxX; ++cx)
            {
                if (cx == originX && cy == originY) continue;
                if (!isCaveRockAt(cx, cy) && !isRegularTallWallAt(cx, cy)) continue;
                const auto [h, v] = wallFootprint(cx, cy, true);
                nearbyBlockers.push_back(h);
                if (h.x0 != v.x0 || h.x1 != v.x1 || h.y0 != v.y0 || h.y1 != v.y1)
                    nearbyBlockers.push_back(v);
            }
        }
    };
    auto slabScaleAgainstBlockers = [&](
        float segX0, float segY0, float segX1, float segY1, float dx, float dy) -> float {
        const float exMin = std::min(segX0, segX1);
        const float exMax = std::max(segX0, segX1);
        const float eyMin = std::min(segY0, segY1);
        const float eyMax = std::max(segY0, segY1);
        float maxScale = 1.0f;
        constexpr float kInf = 1e9f;
        for (const auto& r : nearbyBlockers)
        {
            float txLo = -kInf;
            float txHi = kInf;
            if (std::abs(dx) < 1e-6f)
            {
                if (exMax <= r.x0 || exMin >= r.x1) continue;
            }
            else if (dx > 0.0f)
            {
                txLo = (r.x0 - exMax) / dx;
                txHi = (r.x1 - exMin) / dx;
            }
            else
            {
                txLo = (r.x1 - exMin) / dx;
                txHi = (r.x0 - exMax) / dx;
            }

            float tyLo = -kInf;
            float tyHi = kInf;
            if (std::abs(dy) < 1e-6f)
            {
                if (eyMax <= r.y0 || eyMin >= r.y1) continue;
            }
            else if (dy > 0.0f)
            {
                tyLo = (r.y0 - eyMax) / dy;
                tyHi = (r.y1 - eyMin) / dy;
            }
            else
            {
                tyLo = (r.y1 - eyMin) / dy;
                tyHi = (r.y0 - eyMax) / dy;
            }

            const float tEnter = std::max({ 0.0f, txLo, tyLo });
            const float tExit = std::min({ maxScale, txHi, tyHi });
            // Treat a grazing contact within float precision as a tangent.
            if (tEnter + 1e-6f < tExit)
            {
                maxScale = std::min(maxScale, std::max(0.0f, tEnter));
            }
        }
        return maxScale;
    };
    // Parameterize a shoulder by its transverse coordinate u and distance t along the ray.
    // Inside a blocker's normal slab, first contact is either its near face (constant t)
    // or its side face (linear in u). Split at the projected intersections of these faces.
    struct ShoulderSlab { double enter, exit, lo, hi; };
    std::vector<ShoulderSlab> shoulderSlabs;
    std::vector<double> cuts;
    auto emitShoulder = [&](SDL_FPoint a, SDL_FPoint b, SDL_FPoint ray, float elevation, std::uint8_t alpha) {
        const bool vertical = a.x == b.x;
        const double face = vertical ? a.x : a.y;
        const double normal = vertical ? ray.x : ray.y;
        const double tangent = vertical ? ray.y : ray.x;
        const double start = vertical ? a.y : a.x, end = vertical ? b.y : b.x;
        const auto [lo, hi] = std::minmax(start, end);
        shoulderSlabs.clear();
        for (const auto& rect : nearbyBlockers)
        {
            double enter = ((vertical ? rect.x0 : rect.y0) - face) / normal;
            double exit = ((vertical ? rect.x1 : rect.y1) - face) / normal;
            if (enter > exit) std::swap(enter, exit);
            enter = std::max(0.0, enter);
            exit = std::min(1.0, exit);
            const double sideLo = vertical ? rect.y0 : rect.x0, sideHi = vertical ? rect.y1 : rect.x1;
            if (enter < exit && lo + std::min(tangent * enter, tangent * exit) < sideHi
                && hi + std::max(tangent * enter, tangent * exit) > sideLo)
                shoulderSlabs.push_back({ enter, exit, sideLo, sideHi });
        }

        cuts = { lo, hi };
        for (const auto& slab : shoulderSlabs)
        {
            // Include crossings between different blockers where their nearest faces exchange order.
            for (const auto& other : shoulderSlabs)
                for (double depth : { other.enter, other.exit })
                    for (double side : { slab.lo, slab.hi })
                    {
                        const double u = side - tangent * depth;
                        if (u > lo && u < hi) cuts.push_back(u);
                    }
        }
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        if (start > end) std::reverse(cuts.begin(), cuts.end());
        for (std::size_t i = 1; i < cuts.size(); ++i)
        {
            const double u0 = cuts[i - 1], u1 = cuts[i], mid = (u0 + u1) * 0.5;
            if (static_cast<float>(u0) == static_cast<float>(u1)) continue;
            double t0 = 1, t1 = 1;
            for (const auto& slab : shoulderSlabs)
            {
                const double nearSide = tangent > 0 ? slab.lo : slab.hi;
                const double farSide = tangent > 0 ? slab.hi : slab.lo;
                auto firstHit = [&](double u) { return std::max(slab.enter, (nearSide - u) / tangent); };
                if (firstHit(mid) < std::min(slab.exit, (farSide - mid) / tangent))
                {
                    t0 = std::min(t0, firstHit(u0));
                    t1 = std::min(t1, firstHit(u1));
                }
            }
            if (t0 == 0 && t1 == 0) continue;
            outShadows.push_back({
                .shape = BattleShadowShape::WallStrip,
                .edgeX0 = vertical ? a.x : static_cast<float>(u0),
                .edgeY0 = vertical ? static_cast<float>(u0) : a.y,
                .edgeX1 = vertical ? b.x : static_cast<float>(u1),
                .edgeY1 = vertical ? static_cast<float>(u1) : b.y,
                .castDx = ray.x, .castDy = ray.y, .elevationPx = elevation, .alpha = alpha,
                .tipScale0 = static_cast<float>(t0), .tipScale1 = static_cast<float>(t1),
            });
        }
    };
    // Subdivide an exposed wall edge into sub-strips, applying exact full-width Minkowski slab clipping
    // against every nearby blocker rectangle and merging contiguous equal-scale runs.
    // Every emitted quad is the exact swept parallelogram [e0..e1] + [0..runScale] * (rayDx, rayDy),
    // matching slabScaleAgainstBlockers identically so no interior point can intersect any blocker rect.
    constexpr int kSlices = 4;
    auto emitClippedWallStrip = [&](
        float e0x, float e0y, float e1x, float e1y, float rayDx, float rayDy,
        float elevPx, std::uint8_t alpha, const std::array<float, kSlices>& scales) {
        int runStart = 0;
        while (runStart < kSlices)
        {
            const float runScale = scales[static_cast<std::size_t>(runStart)];
            int runEnd = runStart + 1;
            while (runEnd < kSlices && scales[static_cast<std::size_t>(runEnd)] == runScale)
            {
                ++runEnd;
            }
            if (runScale > 1e-3f)
            {
                const float u0 = static_cast<float>(runStart) / static_cast<float>(kSlices);
                const float u1 = static_cast<float>(runEnd) / static_cast<float>(kSlices);
                outShadows.push_back({
                    .shape = BattleShadowShape::WallStrip,
                    .edgeX0 = e0x + (e1x - e0x) * u0,
                    .edgeY0 = e0y + (e1y - e0y) * u0,
                    .edgeX1 = e0x + (e1x - e0x) * u1,
                    .edgeY1 = e0y + (e1y - e0y) * u1,
                    .castDx = rayDx * runScale,
                    .castDy = rayDy * runScale,
                    .elevationPx = elevPx,
                    .alpha = alpha,
                });
            }
            runStart = runEnd;
        }
    };
    auto emitWallBaseTuck = [&](
        float e0x,
        float e0y,
        float e1x,
        float e1y,
        float tuckDx,
        float tuckDy,
        float elevPx,
        std::uint8_t alpha) {
        outShadows.push_back({
            .shape = BattleShadowShape::WallStrip,
            .edgeX0 = e0x,
            .edgeY0 = e0y,
            .edgeX1 = e1x,
            .edgeY1 = e1y,
            .castDx = tuckDx,
            .castDy = tuckDy,
            .elevationPx = elevPx,
            .alpha = alpha,
            .uniformBaseAlpha = true,
        });
    };
    const bool hasHeights = buildingHeights.size() >= static_cast<std::size_t>(BiomeKitScenePlan::kCellCount)
        && heightPixelScale > 0;

    // The kits' 230–280 px trees carry most foliage in the upper two thirds.
    // Project the crown rather than the trunk, stretching its proxy in low sunlight.
    const auto treeOffset = profile.sun.gridShadow(124.0f);
    const auto propOffset = profile.sun.gridShadow(11.0f);
    const auto tallRay = profile.sun.gridShadow(96.0f);
    const auto lowRay = profile.sun.gridShadow(53.0f);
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

            // Classic KYS smap / BiomeKit ground diamonds and wall bases sit 16 logical pixels above (x, y)'s
            // world anchor (classic_center_offset_y = LOGICAL_TILE_H - 2 = 16 in build_biome_kit.py), whereas
            // Paper 2.5D meshes sit directly on pos45To90 at z = 0.
            constexpr float kClassicTileCenterOffsetPx = 16.0f;
            const float gx = static_cast<float>(x);
            const float gy = static_cast<float>(y);
            float elevPx = (layout == BattleShadowLayout::ClassicIsometric) ? kClassicTileCenterOffsetPx : 0.0f;
            if (hasHeights)
            {
                const int bh = static_cast<int>(buildingHeights[static_cast<std::size_t>(y * kGrid + x)]) * heightPixelScale;
                if (bh > 2)
                {
                    elevPx += static_cast<float>(bh);
                }
            }

            if (kind == ShadowCasterKind::Tree)
            {
                outShadows.push_back({
                    .shape = BattleShadowShape::RadialEllipse,
                    .gridX = gx + treeOffset.x,
                    .gridY = gy + treeOffset.y,
                    .halfGridX = 1.35f + 0.35f * std::abs(treeOffset.x),
                    .halfGridY = 1.35f + 0.35f * std::abs(treeOffset.y),
                    .elevationPx = elevPx,
                    .alpha = profile.treeShadowAlpha,
                    .canopy = true,
                });
            }
            else if (kind == ShadowCasterKind::Prop)
            {
                outShadows.push_back({
                    .shape = BattleShadowShape::RadialEllipse,
                    .gridX = gx + propOffset.x,
                    .gridY = gy + propOffset.y,
                    .halfGridX = 0.58f,
                    .halfGridY = 0.52f,
                    .elevationPx = elevPx,
                    .alpha = profile.propShadowAlpha,
                });
            }
            else if (kind == ShadowCasterKind::TallWall || kind == ShadowCasterKind::LowWall)
            {
                const bool tall = kind == ShadowCasterKind::TallWall;
                const float wallHeight = BattleSceneRenderMath::paperCellWallHeight(&cell);
                const bool rail = layout == BattleShadowLayout::Paper25D && cell.paperRail.valid();
                const auto ray = rail ? profile.sun.gridShadow(RiversideKitSprite::kPaperRailHeight)
                    : layout == BattleShadowLayout::Paper25D && wallHeight > 0
                        ? profile.sun.gridShadow(wallHeight) : (tall ? tallRay : lowRay);
                const int sx = ray.x < 0 ? -1 : 1;
                const int sy = ray.y < 0 ? -1 : 1;
                const auto [h, v] = wallFootprint(x, y, tall);
                const bool cross = layout == BattleShadowLayout::ClassicIsometric && !isCaveRockAt(x, y);
                const auto alphaX = tall ? profile.tallWallShadowAlpha : profile.lowWallShadowAlpha;
                const auto alphaY = static_cast<std::uint8_t>(std::lround(alphaX * 0.92f));
                const float faceX = sx > 0 ? v.x1 : v.x0;
                const float faceY = sy > 0 ? h.y1 : h.y0;
                const float yStart = sy > 0 ? v.y1 : v.y0, yEnd = sy > 0 ? v.y0 : v.y1;
                const float xStart = sx > 0 ? h.x0 : h.x1, xEnd = sx > 0 ? h.x1 : h.x0;
                struct Edge { SDL_FPoint a, b; std::uint8_t alpha; };
                std::array<Edge, 8> edges;
                int count = 0;
                auto addFace = [&](bool vertical, float face, float start, float end) {
                    auto segment = [&](float a, float b) {
                        if (a == b) return;
                        edges[count++] = vertical ? Edge{ {face, a}, {face, b}, alphaX }
                                                  : Edge{ {a, face}, {b, face}, alphaY };
                    };
                    if (start == end) return;
                    const int nx = x + (vertical ? sx : 0), ny = y + (vertical ? 0 : sy);
                    if (face == (vertical ? xEnd : yStart) && isBlockedNeighbor(nx, ny))
                    {
                        // Remove only the interval touching the neighbor. A narrower post can
                        // leave part of the end of an arm exposed.
                        const bool neighborTall = classifyShadowCaster(plan.at(nx, ny).foregroundPrimary) != ShadowCasterKind::LowWall;
                        const auto [nh, nv] = wallFootprint(nx, ny, neighborTall);
                        const auto& bar = vertical ? nh : nv;
                        const float nearFace = vertical ? (sx > 0 ? bar.x0 : bar.x1) : (sy > 0 ? bar.y0 : bar.y1);
                        if (face == nearFace)
                        {
                            const float lo = std::min(start, end), hi = std::max(start, end);
                            const float cutLo = std::clamp(vertical ? bar.y0 : bar.x0, lo, hi);
                            const float cutHi = std::clamp(vertical ? bar.y1 : bar.x1, lo, hi);
                            segment(start, start < end ? cutLo : cutHi);
                            segment(start < end ? cutHi : cutLo, end);
                            return;
                        }
                    }
                    segment(start, end);
                };
                // The open Paper railing spans the tile center, not the edge of a solid block.
                if (rail && ray.y != 0)
                {
                    const int mask = cell.paperRail.spriteId - RiversideKitSprite::kPaperRailBase;
                    const float left = gx - (mask & 8 ? 0.5f : 0.1f);
                    const float right = gx + (mask & 2 ? 0.5f : 0.1f);
                    edges[count++] = { {left, gy}, {right, gy}, profile.lowWallShadowAlpha };
                }
                // Trace the downstream boundary of the union of the two rectangular bars.
                if (!rail && ray.x != 0)
                {
                    if (xEnd == faceX)
                        addFace(true, faceX, yStart, yEnd);
                    else
                    {
                        addFace(true, faceX, yStart, faceY);
                        addFace(true, xEnd, faceY, sy > 0 ? h.y0 : h.y1);
                        addFace(true, faceX, sy > 0 ? h.y0 : h.y1, yEnd);
                    }
                }
                if (!rail && ray.y != 0)
                {
                    if (yStart == faceY)
                        addFace(false, faceY, xStart, xEnd);
                    else
                    {
                        addFace(false, faceY, xStart, sx > 0 ? v.x0 : v.x1);
                        addFace(false, yStart, sx > 0 ? v.x0 : v.x1, faceX);
                        addFace(false, faceY, faceX, xEnd);
                    }
                }
                if (!count) continue;
                collectNearbyBlockers(x, y, ray);
                if (cross)
                {
                    nearbyBlockers.push_back(h);
                    nearbyBlockers.push_back(v);
                }
                // Clip each slice, then reconcile the tips of edges sharing a corner.
                std::array<std::array<float, kSlices>, 8> scales{};
                for (int i = 0; i < count; ++i)
                {
                    const auto& [a, b, alpha] = edges[i];
                    for (int k = 0; k < kSlices; ++k)
                    {
                        const float u = static_cast<float>(k) / kSlices;
                        const float uEnd = static_cast<float>(k + 1) / kSlices;
                        scales[i][k] = slabScaleAgainstBlockers(std::lerp(a.x, b.x, u), std::lerp(a.y, b.y, u),
                            std::lerp(a.x, b.x, uEnd), std::lerp(a.y, b.y, uEnd), ray.x, ray.y);
                    }
                    for (int j = 0; j < i; ++j)
                    {
                        auto share = [](SDL_FPoint p, SDL_FPoint q, float& first, float& second) {
                            if (p.x == q.x && p.y == q.y) first = second = std::min(first, second);
                        };
                        share(a, edges[j].b, scales[i].front(), scales[j].back());
                        share(b, edges[j].a, scales[i].back(), scales[j].front());
                    }
                }
                for (int i = 0; i < count; ++i)
                {
                    const auto& [a, b, alpha] = edges[i];
                    if (cross)
                    {
                        const float dx = a.x == b.x ? faceX - gx : 0.0f;
                        const float dy = a.y == b.y ? faceY - gy : 0.0f;
                        emitWallBaseTuck(a.x - dx, a.y - dy, b.x - dx, b.y - dy, dx, dy, elevPx, alpha);
                    }
                    const bool recessed = a.x == b.x ? a.x != xEnd : a.y != yStart;
                    if (cross && recessed && ray.x != 0 && ray.y != 0)
                    {
                        emitShoulder(a, b, ray, elevPx, alpha);
                        continue;
                    }
                    emitClippedWallStrip(a.x, a.y, b.x, b.y, ray.x, ray.y, elevPx, alpha, scales[i]);
                }
            }
        }
    }
}

void BattleShadeField::rebuild(std::span<const BattleCastShadow> shadows, const BattleAtmosphereProfile& profile)
{
    coverage_.assign(kShadeStride * kShadeStride, 0.0f);
    for (const auto& s : shadows)
    {
        if (!s.canopy && s.shape != BattleShadowShape::WallStrip) continue;
        const float ex = s.edgeX1 - s.edgeX0, ey = s.edgeY1 - s.edgeY0;
        const float det = ex * s.castDy - ey * s.castDx;
        if (!s.canopy && std::abs(det) < 1e-6f) continue;
        const float opacity = relativeOpacity(s.alpha, profile);
        // Inverting the Classic projection raises both grid coordinates by elevation / 36.
        const float lift = s.elevationPx / kTileWF;
        auto bounds = [&](float center, float radius, float start, float end, float ray) {
            const float lo = s.canopy ? center - radius : std::min(start, end) + std::min(0.f, ray);
            const float hi = s.canopy ? center + radius : std::max(start, end) + std::max(0.f, ray);
            return std::pair{std::max(0, int(std::ceil((lo - lift) * kShadeSamples))),
                             std::min(kShadeStride - 1, int(std::floor((hi - lift) * kShadeSamples)))};
        };
        const auto [x0, x1] = bounds(s.gridX, s.halfGridX, s.edgeX0, s.edgeX1, s.castDx);
        const auto [y0, y1] = bounds(s.gridY, s.halfGridY, s.edgeY0, s.edgeY1, s.castDy);
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                const float gx = float(x) / kShadeSamples + lift, gy = float(y) / kShadeSamples + lift;
                float weight;
                if (s.canopy)
                {
                    const float dx = (gx - s.gridX) / s.halfGridX, dy = (gy - s.gridY) / s.halfGridY;
                    weight = 0.64f * std::max(0.0f, 1.0f - dx * dx - dy * dy);
                }
                else
                {
                    // Invert edge + cast, including the different blocker distances at each end.
                    const float dx = gx - s.edgeX0, dy = gy - s.edgeY0;
                    const float u = (dx * s.castDy - dy * s.castDx) / det;
                    const float t = (ex * dy - ey * dx) / det;
                    if (u < 0 || u > 1 || t < 0 || t > std::lerp(s.tipScale0, s.tipScale1, u)) continue;
                    weight = s.uniformBaseAlpha ? 1.0f : wallCoverage(t);
                }
                auto& value = coverage_[y * kShadeStride + x];
                value = std::max(value, opacity * weight);
            }
        }
    }
}

float BattleShadeField::sample(Pointf world) const
{
    const float x = ((world.y + world.x) / (2 * kTileWF) - kGridF * 0.5f) * kShadeSamples;
    const float y = ((world.y - world.x) / (2 * kTileWF) + kGridF * 0.5f) * kShadeSamples;
    if (coverage_.empty() || x < 0 || y < 0 || x >= kShadeStride - 1 || y >= kShadeStride - 1) return 0;
    const int i = int(y) * kShadeStride + int(x);
    auto row = [&](int j) { return std::lerp(coverage_[j], coverage_[j + 1], x - int(x)); };
    const float grounded = std::clamp(1.0f - world.z / 96.0f, 0.0f, 1.0f);
    return std::lerp(row(i), row(i + kShadeStride), y - int(y)) * grounded;
}

Color BattleAtmosphere::applySpriteLight(Color base, SDL_FColor cloud, float shade, SDL_Color shadowTint)
{
    // Keep the painted highlights readable. Cool the shadow side, but never change alpha or the additive pass.
    auto channel = [shade](std::uint8_t value, float sky, std::uint8_t tint, float response) {
        const float dim = std::min(0.22f, (1.0f - float(tint) / 255) * response) * shade;
        return static_cast<std::uint8_t>(std::lround(value * sky * (1.0f - dim)));
    };
    return {channel(base.r, cloud.r, shadowTint.r, 0.61f), channel(base.g, cloud.g, shadowTint.g, 0.52f),
            channel(base.b, cloud.b, shadowTint.b, 0.39f), base.a};
}

void BattleAtmosphere::buildCastShadowQuads(
    std::span<const BattleCastShadow> shadows,
    const BattleAtmosphereProfile& profile,
    std::vector<BattleGroundQuad>& outQuads,
    float shadowIntensityScale,
    bool wallStripsOnly,
    bool maskMode)
{
    outQuads.clear();
    outQuads.reserve(shadows.size());
    const auto shadowColor = shadowColorAtElevation(profile);
    const float clampedScale = std::clamp(shadowIntensityScale, 0.35f, 1.25f);
    // Left half of the 128x64 shadow atlas [0..62]/128 holds the soft radial ellipse;
    // right half [67..126.5]/128 holds the crisp architectural wall-shadow gradient strip.
    constexpr float kStripUBase = 67.0f / 128.0f;
    constexpr float kStripUTip = 126.5f / 128.0f;
    for (const auto& s : shadows)
    {
        if (wallStripsOnly && s.shape != BattleShadowShape::WallStrip)
        {
            continue;
        }
        const SDL_FColor col = maskMode
            ? SDL_FColor{ 0.0f, 0.0f, 0.0f, relativeOpacity(s.alpha, profile) }
            : toFColor(shadowColor, static_cast<std::uint8_t>(
                  std::clamp(std::lround(static_cast<float>(s.alpha) * clampedScale), 0L, 255L)));
        const std::size_t before = outQuads.size();
        if (s.shape == BattleShadowShape::RadialEllipse)
        {
            pushClampedGridQuad(
                outQuads,
                s.gridX - s.halfGridX,
                s.gridX + s.halfGridX,
                s.gridY - s.halfGridY,
                s.gridY + s.halfGridY,
                kRadialU0, kRadialU1, 0.0f, 1.0f,
                col);
        }
        else
        {
            const float tipU = s.uniformBaseAlpha ? kStripUBase : kStripUTip;
            std::array<GridClipVertex, 8> polyA{
                GridClipVertex{ s.edgeX0, s.edgeY0, kStripUBase, 0.5f },
                GridClipVertex{ s.edgeX0 + s.castDx * s.tipScale0, s.edgeY0 + s.castDy * s.tipScale0, std::lerp(kStripUBase, tipU, s.tipScale0), 0.5f },
                GridClipVertex{ s.edgeX1 + s.castDx * s.tipScale1, s.edgeY1 + s.castDy * s.tipScale1, std::lerp(kStripUBase, tipU, s.tipScale1), 0.5f },
                GridClipVertex{ s.edgeX1, s.edgeY1, kStripUBase, 0.5f },
            };
            appendClippedGridQuad(polyA, col, outQuads);
        }
        if (s.elevationPx != 0.0f)
        {
            // Screen Y is wy90 * 0.5, so subtracting 2 * elevationPx lifts every emitted quad flush onto elevated decks.
            for (std::size_t qIdx = before; qIdx < outQuads.size(); ++qIdx)
            {
                for (float& wy : outQuads[qIdx].wy90)
                {
                    wy -= s.elevationPx * 2.0f;
                }
            }
        }
    }
}

BattleSilhouetteCaster BattleAtmosphere::makeClassicSilhouetteCaster(
    SDL_Texture* rawTex,
    SDL_Rect frameSrc,
    float texW,
    float texH,
    float texDx,
    float texDy,
    float drawnFootX,
    float drawnFootY,
    float scale,
    float opacity,
    const SpriteShadowFootprint& footprint,
    float contactRadius,
    float contactOpacity,
    bool animatedActor,
    float altitude)
{
    const float originX = drawnFootX - texDx;
    const float originY = drawnFootY - texDy;
    const float fullScaledW = texW * scale;
    const float fullScaledH = texH * scale;
    if (footprint.valid && footprint.solidBounds.w > 0 && footprint.solidBounds.h > 0)
    {
        const int sx = std::clamp(footprint.solidBounds.x, 0, frameSrc.w);
        const int sy = std::clamp(footprint.solidBounds.y, 0, frameSrc.h);
        const int sw = std::clamp(footprint.solidBounds.w, 0, frameSrc.w - sx);
        const int sh = std::clamp(footprint.solidBounds.h, 0, frameSrc.h - sy);
        if (sw > 0 && sh > 0)
        {
            // A changing pose can make a sleeve and a boot look like the two legs of a prop.
            // Keep the authored horizontal pivot and the lowest solid row for fighters.
            const float footX = animatedActor ? drawnFootX : originX + footprint.refX * scale;
            const float footY = originY + (animatedActor ? float(sy + sh) : footprint.refY) * scale;
            const float solidOriginX = originX + static_cast<float>(sx) * scale;
            const float solidOriginY = originY + static_cast<float>(sy) * scale;
            const float scaledW = static_cast<float>(sw) * scale;
            const float scaledH = static_cast<float>(sh) * scale;
            return {
                .texture = rawTex,
                .srcRect = SDL_Rect{ frameSrc.x + sx, frameSrc.y + sy, sw, sh },
                .footX = footX,
                .footY = footY,
                .dx = footX - solidOriginX,
                .dy = footY - solidOriginY,
                .scaledW = scaledW,
                .scaledH = scaledH,
                .opacity = opacity,
                .contentW = scaledW,
                .contentH = scaledH,
                .contactRadius = contactRadius,
                .contactOpacity = contactOpacity,
                .clampRootToGround = true,
                .altitude = altitude,
                .groundSlope = animatedActor ? 0.0f : footprint.slope,
            };
        }
    }
    return {
        .texture = rawTex,
        .srcRect = frameSrc,
        .footX = drawnFootX,
        .footY = drawnFootY,
        .dx = texDx,
        .dy = texDy,
        .scaledW = fullScaledW,
        .scaledH = fullScaledH,
        .opacity = opacity,
        .contentW = fullScaledW,
        .contentH = fullScaledH,
        .contactRadius = contactRadius,
        .contactOpacity = contactOpacity,
        .clampRootToGround = true,
        .altitude = altitude,
        .groundSlope = 0.0f,
    };
}

void BattleAtmosphere::appendClassicSilhouetteQuad(
    const BattleSunLight& sun,
    const BattleSilhouetteCaster& caster,
    bool radial,
    float texW,
    float texH,
    float viewW,
    float viewH,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (!caster.texture || texW <= 0.0f || texH <= 0.0f
        || caster.scaledW <= 0.0f || caster.scaledH <= 0.0f
        || viewW <= 0.0f || viewH <= 0.0f || caster.opacity <= 0.0f)
    {
        return;
    }
    const float effectiveW = caster.contentW > 0.0f ? caster.contentW : caster.scaledW;
    const float effectiveH = caster.contentH > 0.0f ? caster.contentH : caster.scaledH;
    const auto offset = sun.classicShadowPerZ();
    const float invBaseLen = 1.0f / std::hypot(1.0f, caster.groundSlope);
    const SDL_FPoint baseRight{ invBaseLen, caster.groundSlope * invBaseLen };
    const float weight = silhouetteLayerWeight(offset, baseRight, effectiveW, effectiveH, radial);
    if (weight == 0) return;

    const SDL_FColor maskCol{ 0.0f, 0.0f, 0.0f, weight * std::clamp(caster.opacity, 0.0f, 1.0f) };
    if (radial)
    {
        // Keep full width for character-sized sprites while capping tall wide trees so isometric radial canopies stay grounded.
        const float halfW = effectiveW > 96.0f
            ? 48.0f + (effectiveW - 96.0f) * 0.22f
            : effectiveW * 0.5f;
        const float left = caster.footX - halfW;
        const float right = caster.footX + halfW;
        const float top = caster.footY - (1.0f - kRadialBehindFeet) * effectiveH;
        const float bottom = caster.footY + kRadialBehindFeet * effectiveH;
        const SDL_FPoint rightAxis = radialShadowRight(offset);
        auto projectRadial = [&](float x, float y) -> SDL_FPoint {
            const float h = caster.footY - y + caster.altitude;
            return {
                caster.footX + (x - caster.footX) * rightAxis.x + h * offset.x,
                caster.footY + (x - caster.footX) * rightAxis.y + h * offset.y,
            };
        };
        const SDL_FPoint pTL = projectRadial(left, top);
        const SDL_FPoint pTR = projectRadial(right, top);
        const SDL_FPoint pBR = projectRadial(right, bottom);
        const SDL_FPoint pBL = projectRadial(left, bottom);
        const float minX = std::min({ pTL.x, pTR.x, pBR.x, pBL.x });
        const float maxX = std::max({ pTL.x, pTR.x, pBR.x, pBL.x });
        const float minY = std::min({ pTL.y, pTR.y, pBR.y, pBL.y });
        const float maxY = std::max({ pTL.y, pTR.y, pBR.y, pBL.y });
        if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH) return;
        pushQuad(
            vertices, indices,
            pTL, pTR, pBR, pBL,
            { kRadialU0, 0.0f }, { kRadialU1, 0.0f }, { kRadialU1, 1.0f }, { kRadialU0, 1.0f },
            maskCol);
        return;
    }

    const float left = caster.footX - caster.dx;
    const float right = left + caster.scaledW;
    const float top = caster.footY - caster.dy;
    const float rawBottom = top + caster.scaledH;
    const float u0 = static_cast<float>(caster.srcRect.x) / texW;
    const float v0 = static_cast<float>(caster.srcRect.y) / texH;
    const float u1 = static_cast<float>(caster.srcRect.x + caster.srcRect.w) / texW;
    const float v1 = static_cast<float>(caster.srcRect.y + caster.srcRect.h) / texH;

    struct SpriteClipVert { float x; float y; float u; float v; };
    std::array<SpriteClipVert, 5> poly{};
    std::size_t polyCount = 4;
    const std::array<SpriteClipVert, 4> rectVerts{{
        { left, top, u0, v0 },
        { right, top, u1, v0 },
        { right, rawBottom, u1, v1 },
        { left, rawBottom, u0, v1 },
    }};

    auto groundYAt = [&](float x) -> float {
        return caster.footY + caster.groundSlope * (x - caster.footX);
    };

    if (caster.clampRootToGround)
    {
        // Clip sprite geometry to y <= groundY(x) so baked ground shadows below feet/legs never project backward.
        polyCount = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& a = rectVerts[i];
            const auto& b = rectVerts[(i + 1) % 4];
            const float da = groundYAt(a.x) - a.y;
            const float db = groundYAt(b.x) - b.y;
            const bool aIn = da >= 0.0f;
            const bool bIn = db >= 0.0f;
            if (aIn) poly[polyCount++] = a;
            if (aIn != bIn)
            {
                const float t = da / (da - db);
                poly[polyCount++] = {
                    std::lerp(a.x, b.x, t),
                    std::lerp(a.y, b.y, t),
                    std::lerp(a.u, b.u, t),
                    std::lerp(a.v, b.v, t),
                };
            }
        }
        if (polyCount < 3) return;
    }
    else
    {
        for (std::size_t i = 0; i < 4; ++i) poly[i] = rectVerts[i];
    }

    std::array<SDL_FPoint, 5> projected{};
    float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f;
    for (std::size_t i = 0; i < polyCount; ++i)
    {
        const float gy = groundYAt(poly[i].x);
        const float h = gy - poly[i].y + caster.altitude;
        projected[i] = {
            poly[i].x + h * offset.x,
            gy + h * offset.y,
        };
        minX = std::min(minX, projected[i].x);
        maxX = std::max(maxX, projected[i].x);
        minY = std::min(minY, projected[i].y);
        maxY = std::max(maxY, projected[i].y);
    }
    if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH)
    {
        return;
    }

    const int base = static_cast<int>(vertices.size());
    for (std::size_t i = 0; i < polyCount; ++i)
    {
        auto color = maskCol;
        const float height = groundYAt(poly[i].x) - poly[i].y;
        color.a *= std::lerp(1.0f, kSilhouetteTipAlpha, std::clamp(height / effectiveH, 0.0f, 1.0f));
        vertices.push_back({ projected[i], color, { poly[i].u, poly[i].v } });
    }
    for (std::size_t i = 1; i + 1 < polyCount; ++i)
    {
        indices.push_back(base);
        indices.push_back(base + static_cast<int>(i));
        indices.push_back(base + static_cast<int>(i + 1));
    }
}

void BattleAtmosphere::appendClassicContactShadowQuad(
    const BattleSilhouetteCaster& caster,
    float viewW,
    float viewH,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices,
    bool maskMode)
{
    if (caster.contactRadius <= 0.0f || caster.opacity <= 0.0f) return;
    if (!maskMode && caster.contactOpacity <= 0.0f) return;
    // A stance is wider than it is deep. Keep contact under the boots, not just between them.
    const float rx = caster.contactRadius * (maskMode ? 1.85f : 1.60f);
    const float ry = caster.contactRadius * (maskMode ? 0.55f : 0.40f);
    const float x0 = caster.footX - rx;
    const float x1 = caster.footX + rx;
    const float y0 = caster.footY - ry;
    const float y1 = caster.footY + ry;
    if (x1 < 0.0f || x0 > viewW || y1 < 0.0f || y0 > viewH) return;
    const SDL_FColor col = maskMode
        ? SDL_FColor{ 0.0f, 0.0f, 0.0f, std::clamp(caster.opacity * 0.68f, 0.0f, 1.0f) }
        : SDL_FColor{ 0.04f, 0.05f, 0.08f, std::clamp(caster.contactOpacity * caster.opacity, 0.0f, 1.0f) };
    pushQuad(
        vertices, indices,
        { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 },
        { kRadialU0, 0.0f }, { kRadialU1, 0.0f }, { kRadialU1, 1.0f }, { kRadialU0, 1.0f },
        col);
}

BattleGroundQuad BattleAtmosphere::paperContactShadow(const BattlePaperSilhouetteCaster& caster, bool maskMode)
{
    const auto [x, y, z] = caster.anchor;
    const float r = maskMode ? caster.contactRadius : caster.contactRadius * 0.80f;
    const auto right = caster.paperRight * (1.55f * r);
    const auto depth = Pointf{-caster.paperRight.y, caster.paperRight.x, 0} * (0.78f * r);
    const SDL_FColor col = maskMode
        ? SDL_FColor{ 0.0f, 0.0f, 0.0f, std::clamp(caster.opacity * 0.90f, 0.0f, 1.0f) }
        : SDL_FColor{ 0.04f, 0.05f, 0.08f, std::clamp(caster.contactOpacity * caster.opacity, 0.0f, 1.0f) };
    return {
        .wx = {x - right.x - depth.x, x + right.x - depth.x, x + right.x + depth.x, x - right.x + depth.x},
        .wy90 = {y - right.y - depth.y, y + right.y - depth.y, y + right.y + depth.y, y - right.y + depth.y},
        .u = {kRadialU0, kRadialU1, kRadialU1, kRadialU0},
        .v = {0, 0, 1, 1},
        .color = col,
    };
}

bool BattleAtmosphere::buildPaperSilhouetteQuad(
    const BattleSunLight& sun,
    const BattlePaperSilhouetteCaster& caster,
    bool radial,
    float texW,
    float texH,
    BattleGroundQuad& outQuad)
{
    if (!caster.texture || texW <= 0.0f || texH <= 0.0f || caster.opacity <= 0.0f)
    {
        return false;
    }
    const float rawHeight = caster.top - caster.bottom;
    if (rawHeight <= 0.0f) return false;
    const float effectiveW = caster.contentW > 0.0f ? caster.contentW : (caster.right - caster.left);
    const float effectiveH = caster.contentH > 0.0f ? caster.contentH : rawHeight;
    const auto offset = sun.worldShadowPerZ();
    const SDL_FPoint paperRight{ caster.paperRight.x, caster.paperRight.y };
    const float weight = silhouetteLayerWeight(offset, paperRight, effectiveW, effectiveH, radial);
    if (weight == 0) return false;
    const auto rightAxis = radial ? radialShadowRight(offset) : paperRight;
    auto projectWorld = [&](float localX, float localZ) -> Pointf {
        return {
            caster.anchor.x + rightAxis.x * localX + offset.x * (caster.anchor.z + localZ),
            caster.anchor.y + rightAxis.y * localX + offset.y * (caster.anchor.z + localZ),
            0.0f,
        };
    };

    float left{}, right{}, top{}, bottom{};
    float u0{}, v0{}, u1{}, v1{};
    if (radial)
    {
        const float halfWidth = effectiveW > 96.0f
            ? 48.0f + (effectiveW - 96.0f) * 0.26f
            : effectiveW * 0.5f;
        left = -halfWidth;
        right = halfWidth;
        top = (1.0f - kRadialBehindFeet) * effectiveH;
        bottom = -kRadialBehindFeet * effectiveH;
        u0 = kRadialU0;
        v0 = 0.0f;
        u1 = kRadialU1;
        v1 = 1.0f;
    }
    else
    {
        left = caster.left;
        right = caster.right;
        top = caster.top;
        // Clamp bottom to 0 on trees/props so baked ground-shadow padding below dy never projects backward toward the sun.
        bottom = caster.clampRootToGround ? std::max(caster.bottom, 0.0f) : caster.bottom;
        if (top <= bottom) return false;
        const float keepFrac = (top - bottom) / rawHeight;
        u0 = static_cast<float>(caster.srcRect.x) / texW;
        v0 = static_cast<float>(caster.srcRect.y) / texH;
        u1 = static_cast<float>(caster.srcRect.x + caster.srcRect.w) / texW;
        v1 = std::lerp(v0, static_cast<float>(caster.srcRect.y + caster.srcRect.h) / texH, keepFrac);
    }

    const Pointf pTL = projectWorld(left, top);
    const Pointf pTR = projectWorld(right, top);
    const Pointf pBR = projectWorld(right, bottom);
    const Pointf pBL = projectWorld(left, bottom);
    outQuad.wx = { pTL.x, pTR.x, pBR.x, pBL.x };
    outQuad.wy90 = { pTL.y, pTR.y, pBR.y, pBL.y };
    outQuad.u = { u0, u1, u1, u0 };
    outQuad.v = { v0, v0, v1, v1 };
    outQuad.color = { 0.0f, 0.0f, 0.0f, weight * std::clamp(caster.opacity, 0.0f, 1.0f) };
    outQuad.topAlphaScale = radial ? 1.0f : kSilhouetteTipAlpha;
    return true;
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
                0.5f / 128.0f, 61.5f / 128.0f, 0.0f, 1.0f,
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
    auto along = profile.sun.gridShadow(1.0f);
    const float length = std::hypot(along.x, along.y);
    along = { along.x / length, along.y / length };
    const SDL_FPoint across{ -along.y, along.x };
    const float extent = 0.5f * kGridF * (std::abs(along.x) + std::abs(along.y));
    const auto dyn = evaluateDynamicState(profile, timeSeconds);
    constexpr int kSegments = 8;

    outQuads.reserve(static_cast<std::size_t>(profile.sunShaftCount * kSegments));

    for (int i = 0; i < profile.sunShaftCount; ++i)
    {
        const float frac = (static_cast<float>(i) + 0.5f) / static_cast<float>(profile.sunShaftCount);
        const float swayTiles = sinWrapped(timeSeconds, 0.24, static_cast<double>(i) * 1.9) * 2.4f;
        const float center = (frac - 0.5f) * kGridF + swayTiles + (hash01(137 + i) - 0.5f) * 7.0f;
        const float halfY = 3.0f + 2.4f * hash01(53 + i);
        const float halfLength = extent * (0.40f + 0.24f * hash01(89 + i));
        const float alongOffset = (hash01(213 + i) - 0.5f) * extent * 0.75f;
        const float breathe = (0.76f + 0.24f * sinWrapped(timeSeconds, 0.45, static_cast<double>(i) * 2.3)) * dyn.sunlightFactor;
        const auto alpha = static_cast<std::uint8_t>(
            std::clamp(static_cast<float>(profile.sunShaftAlpha) * breathe * 0.75f, 0.0f, 255.0f));
        const SDL_FColor col = toFColor(profile.sunShaftColor, alpha);

        for (int s = 0; s < kSegments; ++s)
        {
            const float v0 = static_cast<float>(s) / kSegments;
            const float v1 = static_cast<float>(s + 1) / kSegments;
            auto corner = [&](float u, float v) -> GridClipVertex {
                const float d = alongOffset + (2.0f * v - 1.0f) * halfLength;
                const float w = center + (2.0f * u - 1.0f) * halfY;
                return { 0.5f * kGridF + along.x * d + across.x * w,
                         0.5f * kGridF + along.y * d + across.y * w, u, v };
            };
            appendClippedGridQuad({ corner(0, v0), corner(0, v1), corner(1, v1), corner(1, v0) }, col, outQuads);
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

BattleCloudLayer BattleAtmosphere::cloudLayer(const BattleAtmosphereProfile& profile, double timeSeconds, float cover)
{
    return {
        {float(wrapPositiveD(timeSeconds * profile.cloudScrollX, BattleCloudLayer::width)),
         float(wrapPositiveD(timeSeconds * profile.cloudScrollY, BattleCloudLayer::height))},
        {1 - 0.045f * cover, 1 - 0.04f * cover, 1 - 0.025f * cover, 1},
    };
}

SDL_FColor BattleCloudLayer::sample(std::span<const std::uint8_t> rgba, Pointf world, float opacity) const
{
    if (rgba.empty() || opacity <= 0) return {1, 1, 1, 1};
    constexpr int size = BattleAtmosphere::kCloudTextureSize;
    // Match the texel centers of the linearly filtered, repeating Classic texture.
    const float x = (world.x - scroll.x) * (size / width) - 0.5f;
    const float y = (world.y * 0.5f - scroll.y) * (size / height) - 0.5f;
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    auto offset = [](int u, int v) { return ((v & (size - 1)) * size + (u & (size - 1))) * 4; };
    const int a = offset(ix, iy), b = offset(ix + 1, iy), c = offset(ix, iy + 1), d = offset(ix + 1, iy + 1);
    auto channel = [&](int k, float light) {
        const float top = std::lerp(float(rgba[a + k]), float(rgba[b + k]), x - ix);
        const float bottom = std::lerp(float(rgba[c + k]), float(rgba[d + k]), x - ix);
        return std::lerp(1.0f, light * std::lerp(top, bottom, y - iy) / 255.0f, opacity);
    };
    return {channel(0, tint.r), channel(1, tint.g), channel(2, tint.b), 1};
}

void BattleAtmosphere::appendCloudShadowGeometry(
    const BattleCloudLayer& layer,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices)
{
    if (viewW <= 0.0f || viewH <= 0.0f) return;
    constexpr float kTileWorldW = BattleCloudLayer::width;
    constexpr float kTileWorldH = BattleCloudLayer::height;
    const float offX = float(wrapPositiveD(worldOriginX - layer.scroll.x, kTileWorldW));
    const float offY = float(wrapPositiveD(worldOriginY - layer.scroll.y, kTileWorldH));

    for (float y = -offY; y < viewH; y += kTileWorldH)
    {
        for (float x = -offX; x < viewW; x += kTileWorldW)
        {
            const float left = std::max(0.f, x), right = std::min(viewW, x + kTileWorldW);
            const float top = std::max(0.f, y), bottom = std::min(viewH, y + kTileWorldH);
            const float u0 = (left - x) / kTileWorldW, u1 = std::min(1.f, (right - x) / kTileWorldW);
            const float v0 = (top - y) / kTileWorldH, v1 = std::min(1.f, (bottom - y) / kTileWorldH);
            pushQuad(
                vertices, indices,
                { left, top }, { right, top }, { right, bottom }, { left, bottom },
                { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 },
                layer.tint);
        }
    }
}

void BattleAtmosphere::appendAerialSunRayGeometry(
    const BattleAtmosphereProfile& profile,
    float viewW,
    float viewH,
    float worldOriginX,
    float worldOriginY,
    double timeSeconds,
    std::vector<SDL_Vertex>& vertices,
    std::vector<int>& indices,
    const Camera* camera)
{
    if (profile.aerialRayCount <= 0 || profile.aerialRayAlpha == 0 || viewW <= 0.0f || viewH <= 0.0f)
    {
        return;
    }
    const auto dyn = evaluateDynamicState(profile, timeSeconds);
    // Volumetric diagonal shafts angling from upper-left down-right, wrapping strictly offscreen on both sides.
    const float rayLen = viewH * 1.18f;
    const auto& light = profile.sun.direction();
    // Project the falling light ray: screenY = worldY / 2 - Z.
    const Pointf screen = camera ? camera->screenDirectionAtViewCenter(-light)
                                : Pointf{ -light.x, light.z - light.y * 0.5f };
    const float length = std::hypot(screen.x, screen.y);
    if (length < 1e-6f) return; // A ray along the viewing axis has no screen direction.
    const float dirX = screen.x / length;
    const float dirY = screen.y / length;
    const float perpX = -dirY;
    const float perpY = dirX;
    constexpr float kMaxHalfTop = 60.0f;
    constexpr float kMaxHalfBot = kMaxHalfTop * 1.85f;
    const float maxHorizHalf = std::abs(perpX) * kMaxHalfBot;
    // At minTopX the rightmost bottom corner stays strictly < 0; at maxTopX the leftmost top corner stays strictly > viewW.
    const float minTopX = -(std::max(0.0f, dirX * rayLen) + maxHorizHalf + 32.0f);
    const float maxTopX = viewW - std::min(0.0f, dirX * rayLen) + maxHorizHalf + 32.0f;
    const double spanX = static_cast<double>(maxTopX - minTopX);

    for (int i = 0; i < profile.aerialRayCount; ++i)
    {
        const float frac = (static_cast<float>(i) + 0.35f) / static_cast<float>(profile.aerialRayCount);
        const double drift = wrapPositiveD(timeSeconds * (12.0 + static_cast<double>(i % 2) * 5.0), spanX);
        const double rawTopX = static_cast<double>(frac) * spanX + drift
            - static_cast<double>(worldOriginX) * 0.22
            - static_cast<double>(worldOriginY) * 0.08
            + static_cast<double>(sinWrapped(timeSeconds, 0.26, static_cast<double>(i) * 1.7)) * 42.0;
        const float topX = minTopX + static_cast<float>(wrapPositiveD(rawTopX, spanX));
        const float entryY = dirY >= 0 ? -0.12f : 1.12f;
        const float topY = viewH * std::lerp(frac, entryY, std::abs(dirY));
        const float halfTop = 44.0f + 16.0f * static_cast<float>(i % 2);
        const float halfBot = halfTop * 1.85f;

        const bool filtered = profile.weather == BattleWeatherKind::ForestLeaves || profile.preset == BattleAtmospherePreset::TempleHall;
        const float pulse = (0.68f + 0.32f * sinWrapped(timeSeconds, 0.42, static_cast<double>(i) * 2.1))
            * dyn.sunlightFactor * (filtered ? 0.62f : 0.32f);
        const auto alpha = static_cast<std::uint8_t>(
            std::clamp(static_cast<float>(profile.aerialRayAlpha) * pulse, 0.0f, 255.0f));
        if (alpha == 0)
        {
            continue;
        }
        const SDL_FColor col = toFColor(profile.sunShaftColor, alpha);
        const float botX = topX + dirX * rayLen;
        const float botY = topY + dirY * rayLen;

        pushQuad(
            vertices, indices,
            { topX - perpX * halfTop, topY - perpY * halfTop },
            { topX + perpX * halfTop, topY + perpY * halfTop },
            { botX + perpX * halfBot, botY + perpY * halfBot },
            { botX - perpX * halfBot, botY - perpY * halfBot },
            { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
            col);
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
    const auto dyn = evaluateDynamicState(profile, timeSeconds);
    const float pad = 28.0f;
    const double spanW = static_cast<double>(viewW) + static_cast<double>(pad) * 2.0;
    const double spanH = static_cast<double>(viewH) + static_cast<double>(pad) * 2.0;
    const float glyphU = 1.0f / static_cast<float>(kWeatherAtlasGlyphs);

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
        float sizeX = 4.0f;
        float sizeY = 4.0f;
        float angle = 0.0f;
        int glyph = 0;
        SDL_Color tint{ 255, 255, 255, 255 };
        std::uint8_t alpha = 140;
        double parallax = 0.45;

        bool windDriven = false;
        switch (profile.weather)
        {
        case BattleWeatherKind::SnowFlurries:
        {
            const bool nearLayer = (i % 3 == 0);
            vx = nearLayer ? (28.0 + r2 * 20.0) : (14.0 + r2 * 12.0);
            vy = nearLayer ? (48.0 + r3 * 24.0) : (26.0 + r3 * 16.0);
            swayAmp = (nearLayer ? 18.0 : 10.0) * dyn.windGust;
            swayFreq = 1.2 + r2 * 1.1;
            sizeX = sizeY = nearLayer ? (5.5f + r3 * 3.0f) : (3.2f + r3 * 1.8f);
            glyph = nearLayer ? 3 : 0;
            tint = nearLayer ? SDL_Color{ 246, 250, 255, 255 } : SDL_Color{ 218, 232, 248, 255 };
            alpha = nearLayer ? 185 : 135;
            parallax = nearLayer ? 0.65 : 0.35;
            windDriven = true;
            break;
        }
        case BattleWeatherKind::MountainMistRain:
        {
            const bool isRainDrop = (i % 4 != 0);
            if (isRainDrop)
            {
                if (dyn.rainIntensity < 0.04f)
                {
                    continue;
                }
                vx = 76.0 + r2 * 36.0;
                vy = 320.0 + r3 * 140.0;
                swayAmp = 2.0;
                swayFreq = 0.8;
                sizeX = 2.6f;
                sizeY = 18.0f + r3 * 10.0f;
                angle = -0.24f * dyn.windGust;
                glyph = 4;
                tint = { 206, 224, 244, 255 };
                alpha = static_cast<std::uint8_t>(std::clamp(138.0f * dyn.rainIntensity, 0.0f, 255.0f));
                parallax = 0.55;
                windDriven = true;
            }
            else
            {
                vx = 12.0 + r2 * 10.0;
                vy = 3.0 + r3 * 5.0;
                swayAmp = 14.0;
                swayFreq = 0.65 + r2 * 0.4;
                sizeX = sizeY = 18.0f + r3 * 14.0f;
                glyph = 0;
                tint = { 226, 238, 250, 255 };
                alpha = static_cast<std::uint8_t>(26 + 22 * dyn.cloudCover);
                parallax = 0.30;
                windDriven = true;
            }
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
                swayAmp = 22.0 * dyn.windGust;
                swayFreq = 1.4 + r2 * 0.9;
                sizeX = sizeY = 6.2f + r3 * 2.8f;
                angle = static_cast<float>(wrapPositiveD(timeSeconds * (1.2 + r2), kTwoPiD) + r0 * kTwoPiD);
                glyph = (i % 4 == 0) ? 2 : 1;
                tint = (profile.preset == BattleAtmospherePreset::BambooHermitage)
                    ? SDL_Color{ 138, 186, 108, 255 }
                    : ((i % 4 == 0) ? SDL_Color{ 238, 198, 128, 255 } : SDL_Color{ 208, 134, 72, 255 });
                alpha = 165;
                windDriven = true;
            }
            else
            {
                vx = 7.0 + r2 * 8.0;
                vy = 2.0 + r3 * 4.0;
                swayAmp = 10.0;
                swayFreq = 0.7 + r2 * 0.6;
                sizeX = sizeY = 2.8f + r3 * 1.8f;
                glyph = 0;
                tint = { 255, 246, 214, 255 };
                alpha = static_cast<std::uint8_t>(68 + 42 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.8, r1 * kTwoPiD)));
                windDriven = true;
            }
            break;
        }
        case BattleWeatherKind::CavernDust:
            vx = 4.0 + r2 * 5.0;
            vy = -3.0 - r3 * 4.0;
            swayAmp = 8.0;
            swayFreq = 0.6 + r2 * 0.5;
            sizeX = sizeY = 2.6f + r3 * 2.0f;
            glyph = 0;
            tint = (i % 3 == 0) ? SDL_Color{ 255, 206, 132, 255 } : SDL_Color{ 176, 194, 214, 255 };
            alpha = static_cast<std::uint8_t>(56 + 46 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.4, r0 * kTwoPiD)));
            break;
        case BattleWeatherKind::TempleIncense:
            vx = 5.0 + r2 * 6.0;
            vy = -7.0 - r3 * 6.0;
            swayAmp = 12.0;
            swayFreq = 0.8 + r2 * 0.5;
            sizeX = sizeY = 3.0f + r3 * 2.2f;
            glyph = 0;
            tint = { 255, 242, 202, 255 };
            alpha = static_cast<std::uint8_t>(64 + 48 * (0.5f + 0.5f * sinWrapped(timeSeconds, 1.5, r1 * kTwoPiD)));
            break;
        }

        const double driftX = (windDriven && profile.enableDynamicWeatherCycle)
            ? (wrapPositiveD(timeSeconds * (vx * 1.26), spanW) + vx * static_cast<double>(dyn.windDisplacement))
            : wrapPositiveD(timeSeconds * vx, spanW);
        const double driftY = wrapPositiveD(timeSeconds * vy, spanH);
        const double rawX = static_cast<double>(r0) * spanW + driftX
            + static_cast<double>(sinWrapped(timeSeconds, swayFreq, r1 * kTwoPiD)) * swayAmp
            - static_cast<double>(worldOriginX) * parallax;
        const double rawY = static_cast<double>(r1) * spanH + driftY
            + static_cast<double>(cosWrapped(timeSeconds, swayFreq * 0.7, r0 * kTwoPiD)) * (swayAmp * 0.35)
            - static_cast<double>(worldOriginY) * parallax;
        const float px = static_cast<float>(wrapPositiveD(rawX, spanW)) - pad;
        const float py = static_cast<float>(wrapPositiveD(rawY, spanH)) - pad;

        const float halfX = sizeX * 0.5f;
        const float halfY = sizeY * 0.5f;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        auto rot = [&](float lx, float ly) -> SDL_FPoint {
            return { px + lx * c - ly * s, py + lx * s + ly * c };
        };

        const float u0 = static_cast<float>(glyph) * glyphU;
        const float u1 = u0 + glyphU;
        pushQuad(
            vertices, indices,
            rot(-halfX, -halfY), rot(halfX, -halfY), rot(halfX, halfY), rot(-halfX, halfY),
            { u0, 0.0f }, { u1, 0.0f }, { u1, 1.0f }, { u0, 1.0f },
            toFColor(tint, alpha));
    }
}

std::vector<std::uint8_t> BattleAtmosphere::generateSoftShadowRgba()
{
    constexpr int W = kShadowTextureW;
    constexpr int H = kShadowTextureH;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(W * H * 4), 255);
    for (int y = 0; y < H; ++y)
    {
        const float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(H) * 2.0f - 1.0f;
        for (int x = 0; x < W; ++x)
        {
            float a = 0.0f;
            if (x < 62)
            {
                // Left half [0..61]: soft radial ellipse for tree canopies, furniture contact AO, and cavern torch pools.
                const float nx = (static_cast<float>(x) + 0.5f) / 62.0f * 2.0f - 1.0f;
                const float r = std::hypot(nx, ny);
                const float falloff = std::clamp(1.0f - r, 0.0f, 1.0f);
                a = falloff * falloff * (3.0f - 2.0f * falloff);
            }
            else if (x >= 66 && x <= 125)
            {
                // Right half [66..125]: crisp architectural wall shadow strip (deep baseboard AO + rich body + clean penumbra tip).
                const float t = std::clamp(static_cast<float>(x - 67) / 58.0f, 0.0f, 1.0f);
                a = wallCoverage(t);
            }
            const std::size_t offset = static_cast<std::size_t>((y * W + x) * 4);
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
                const float v = std::lerp(255.0f, std::lerp(float(sunC), float(shadeC), cloud), 0.55f);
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

    for (int glyph = 0; glyph < kWeatherAtlasGlyphs; ++glyph)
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
                else if (glyph == 3)
                {
                    // Crisp soft-edged alpine snow crystal.
                    const float r = std::hypot(nx, ny);
                    const float ang = std::atan2(ny, nx);
                    const float star = 0.72f + 0.18f * std::cos(ang * 6.0f);
                    a = std::clamp((star - r) / 0.34f, 0.0f, 1.0f);
                }
                else
                {
                    // Slender tapered silver rain streak.
                    const float horiz = std::clamp(1.0f - std::abs(nx) * 2.4f, 0.0f, 1.0f);
                    const float vert = std::clamp(1.0f - ny * ny, 0.0f, 1.0f);
                    a = horiz * horiz * vert;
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
