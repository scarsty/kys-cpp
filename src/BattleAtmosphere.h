#pragma once

#include "BiomeKit.h"
#include "Point.h"

#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace KysChess
{

enum class BattleAtmospherePreset : std::uint8_t
{
    SunlitCourtyard,
    ForestBreeze,
    SnowMountain,
    TreasureCavern,
    TempleHall,
};

enum class BattleWeatherKind : std::uint8_t
{
    CourtyardMotesAndLeaves,
    ForestLeaves,
    SnowFlurries,
    CavernDust,
    TempleIncense,
};

struct BattleAtmosphereProfile
{
    BattleAtmospherePreset preset = BattleAtmospherePreset::SunlitCourtyard;
    BattleWeatherKind weather = BattleWeatherKind::CourtyardMotesAndLeaves;

    SDL_Color castShadowColor{ 16, 26, 44, 255 };
    std::uint8_t tallWallShadowAlpha = 58;
    std::uint8_t lowWallShadowAlpha = 42;
    std::uint8_t treeShadowAlpha = 68;

    bool enableCloudShadows = true;
    SDL_Color cloudSunColor{ 255, 253, 246, 255 };
    SDL_Color cloudShadeColor{ 204, 212, 228, 255 };
    float cloudScrollX = 14.0f;
    float cloudScrollY = 6.0f;

    bool enableCavernTorches = false;
    SDL_Color sunShaftColor{ 255, 242, 208, 255 };
    std::uint8_t sunShaftAlpha = 18;
    int sunShaftCount = 3;

    int particleCount = 18;
};

struct BattleCastShadow
{
    // Center and half-extents in grid tile coordinates [0, 64] x [0, 64].
    float gridX{};
    float gridY{};
    float halfGridX{};
    float halfGridY{};
    std::uint8_t alpha{};
};

// Terrain-clamped world-space ground quad shared by Classic 2D and Paper 2.5D projection.
struct BattleGroundQuad
{
    std::array<float, 4> wx{};
    std::array<float, 4> wy90{};
    std::array<float, 4> u{};
    std::array<float, 4> v{};
    SDL_FColor color{};
};

struct PaperClipVertex
{
    Pointf world{};
    float u{};
    float v{};
    float depth{};
};

// Zero-allocation Sutherland-Hodgman clip of a 3D quad against linear depth >= clipDepth with exact linear 3D UV interpolation.
inline std::size_t clipQuadToNearPlane(
    const std::array<PaperClipVertex, 4>& input,
    float clipDepth,
    std::array<PaperClipVertex, 6>& out)
{
    int insideCount = 0;
    for (const auto& v : input)
    {
        if (v.depth >= clipDepth)
        {
            ++insideCount;
        }
    }
    if (insideCount == 0)
    {
        return 0;
    }
    if (insideCount == 4)
    {
        for (std::size_t k = 0; k < 4; ++k)
        {
            out[k] = input[k];
        }
        return 4;
    }
    std::size_t outCount = 0;
    for (std::size_t k = 0; k < 4; ++k)
    {
        const auto& a = input[k];
        const auto& b = input[(k + 1) % 4];
        const bool aIn = a.depth >= clipDepth;
        const bool bIn = b.depth >= clipDepth;
        if (aIn)
        {
            out[outCount++] = a;
        }
        if (aIn != bIn)
        {
            const float t = (clipDepth - a.depth) / (b.depth - a.depth);
            out[outCount++] = {
                {
                    a.world.x + (b.world.x - a.world.x) * t,
                    a.world.y + (b.world.y - a.world.y) * t,
                    a.world.z + (b.world.z - a.world.z) * t,
                },
                a.u + (b.u - a.u) * t,
                a.v + (b.v - a.v) * t,
                clipDepth,
            };
        }
    }
    return outCount >= 3 ? outCount : 0;
}

struct PaperScreenBounds
{
    float minX{};
    float minY{};
    float maxX{};
    float maxY{};
};

// Clips a 3D quad against nearPlane, projects its surviving polygon to screen space, and clamps to the viewport.
template <typename DepthFn, typename ProjectFn>
inline std::optional<PaperScreenBounds> projectClippedPaperQuadBounds(
    const std::array<Pointf, 4>& corners,
    float nearPlane,
    float viewW,
    float viewH,
    DepthFn&& depthOfPoint,
    ProjectFn&& projectPoint)
{
    if (viewW <= 0.0f || viewH <= 0.0f)
    {
        return std::nullopt;
    }
    const float clipDepth = nearPlane + 1e-3f;
    std::array<PaperClipVertex, 4> input{};
    for (std::size_t k = 0; k < 4; ++k)
    {
        input[k] = { corners[k], 0.0f, 0.0f, depthOfPoint(corners[k]) };
    }
    std::array<PaperClipVertex, 6> clipped{};
    const std::size_t outCount = clipQuadToNearPlane(input, clipDepth, clipped);
    if (outCount == 0)
    {
        return std::nullopt;
    }
    float minX = 1e30f;
    float maxX = -1e30f;
    float minY = 1e30f;
    float maxY = -1e30f;
    for (std::size_t k = 0; k < outCount; ++k)
    {
        const Pointf p = projectPoint(clipped[k].world);
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    minX = std::clamp(minX, 0.0f, viewW);
    maxX = std::clamp(maxX, 0.0f, viewW);
    minY = std::clamp(minY, 0.0f, viewH);
    maxY = std::clamp(maxY, 0.0f, viewH);
    if (maxX <= minX || maxY <= minY)
    {
        return std::nullopt;
    }
    return PaperScreenBounds{ minX, minY, maxX, maxY };
}

class BattleAtmosphere
{
public:
    static constexpr int kShadowTextureSize = 64;
    static constexpr int kCloudTextureSize = 256;
    static constexpr int kSunShaftTextureW = 64;
    static constexpr int kSunShaftTextureH = 256;
    static constexpr int kWeatherAtlasW = 64;
    static constexpr int kWeatherAtlasH = 16;

    static BattleAtmosphereProfile profileForBattlefield(int battlefieldId);

    // Scans the visible grid once per camera cell / viewport change and collects directional ground cast shadows.
    static void buildCastShadows(
        const BiomeKitScenePlan& plan,
        const BattleAtmosphereProfile& profile,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::vector<BattleCastShadow>& outShadows);

    // Builds terrain-clamped [0, 64] x [0, 64] world-space ground quads (shared between Classic & Paper 2.5D).
    static void buildCastShadowQuads(
        std::span<const BattleCastShadow> shadows,
        const BattleAtmosphereProfile& profile,
        std::vector<BattleGroundQuad>& outQuads);

    static void buildCavernTorchQuads(
        const BiomeKitScenePlan* plan,
        double timeSeconds,
        std::vector<BattleGroundQuad>& outQuads);

    static void buildSunShaftQuads(
        const BattleAtmosphereProfile& profile,
        double timeSeconds,
        std::vector<BattleGroundQuad>& outQuads);

    static void appendClassicGroundQuads(
        std::span<const BattleGroundQuad> quads,
        float baseWorldX,
        float baseWorldY,
        float dstOffsetX,
        float dstOffsetY,
        float viewW,
        float viewH,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    template <typename DepthFn, typename ProjectFn>
    static void appendPaperGroundQuads(
        std::span<const BattleGroundQuad> quads,
        float groundZ,
        float nearPlane,
        float viewW,
        float viewH,
        DepthFn&& depthOfPoint,
        ProjectFn&& projectPoint,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices,
        int subdivisions = 4)
    {
        if (viewW <= 0.0f || viewH <= 0.0f)
        {
            return;
        }
        const float clipDepth = nearPlane + 1e-3f;
        const int baseSubdiv = std::clamp(subdivisions, 1, 8);
        for (const auto& q : quads)
        {
            std::array<Pointf, 4> corners{};
            float minDepth = 1e30f;
            float maxDepth = -1e30f;
            for (std::size_t k = 0; k < 4; ++k)
            {
                corners[k] = { q.wx[k], q.wy90[k], groundZ };
                const float d = depthOfPoint(corners[k]);
                minDepth = std::min(minDepth, d);
                maxDepth = std::max(maxDepth, d);
            }
            if (maxDepth < clipDepth)
            {
                continue;
            }

            // Subdivide in 3D world space before near-plane clipping and affine SDL screen-space triangle submission
            // so radial peaks stay anchored to their world positions under steep Paper perspective.
            int gridN = baseSubdiv;
            if (baseSubdiv > 1 && (minDepth < 160.0f || (minDepth > 0.0f && maxDepth / minDepth > 1.6f)))
            {
                gridN = std::max(gridN, 6);
            }
            const float invN = 1.0f / static_cast<float>(gridN);
            auto evalGridPoint = [&](int gx, int gy) -> PaperClipVertex {
                const float s = static_cast<float>(gx) * invN;
                const float t = static_cast<float>(gy) * invN;
                const float w00 = (1.0f - s) * (1.0f - t);
                const float w10 = s * (1.0f - t);
                const float w11 = s * t;
                const float w01 = (1.0f - s) * t;
                const Pointf wp{
                    corners[0].x * w00 + corners[1].x * w10 + corners[2].x * w11 + corners[3].x * w01,
                    corners[0].y * w00 + corners[1].y * w10 + corners[2].y * w11 + corners[3].y * w01,
                    groundZ,
                };
                return {
                    wp,
                    q.u[0] * w00 + q.u[1] * w10 + q.u[2] * w11 + q.u[3] * w01,
                    q.v[0] * w00 + q.v[1] * w10 + q.v[2] * w11 + q.v[3] * w01,
                    depthOfPoint(wp),
                };
            };

            std::array<PaperClipVertex, 6> clipped{};
            std::array<SDL_FPoint, 6> screen{};
            for (int row = 0; row < gridN; ++row)
            {
                for (int col = 0; col < gridN; ++col)
                {
                    const std::array<PaperClipVertex, 4> subQuad{
                        evalGridPoint(col, row),
                        evalGridPoint(col + 1, row),
                        evalGridPoint(col + 1, row + 1),
                        evalGridPoint(col, row + 1),
                    };
                    const std::size_t outCount = clipQuadToNearPlane(subQuad, clipDepth, clipped);
                    if (outCount == 0)
                    {
                        continue;
                    }
                    float minX = 1e30f;
                    float maxX = -1e30f;
                    float minY = 1e30f;
                    float maxY = -1e30f;
                    for (std::size_t k = 0; k < outCount; ++k)
                    {
                        const Pointf proj = projectPoint(clipped[k].world);
                        screen[k] = { proj.x, proj.y };
                        minX = std::min(minX, proj.x);
                        maxX = std::max(maxX, proj.x);
                        minY = std::min(minY, proj.y);
                        maxY = std::max(maxY, proj.y);
                    }
                    if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH)
                    {
                        continue;
                    }
                    const int base = static_cast<int>(vertices.size());
                    for (std::size_t k = 0; k < outCount; ++k)
                    {
                        vertices.push_back({ screen[k], q.color, { clipped[k].u, clipped[k].v } });
                    }
                    for (std::size_t k = 1; k + 1 < outCount; ++k)
                    {
                        indices.push_back(base);
                        indices.push_back(base + static_cast<int>(k));
                        indices.push_back(base + static_cast<int>(k + 1));
                    }
                }
            }
        }
    }

    static void appendCloudShadowGeometry(
        const BattleAtmosphereProfile& profile,
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
        double timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    static void appendWeatherParticleGeometry(
        const BattleAtmosphereProfile& profile,
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
        double timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    // One-time procedural RGBA8888 texture generators (zero external asset weight).
    static std::vector<std::uint8_t> generateSoftShadowRgba();
    static std::vector<std::uint8_t> generateCloudShadowRgba(const BattleAtmosphereProfile& profile);
    static std::vector<std::uint8_t> generateSunShaftRgba();
    static std::vector<std::uint8_t> generateWeatherAtlasRgba();
};

}    // namespace KysChess
