#pragma once

#include "BiomeKit.h"
#include "Point.h"

#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <array>
#include <cstdint>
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
        std::vector<int>& indices)
    {
        if (viewW <= 0.0f || viewH <= 0.0f)
        {
            return;
        }
        struct ClipVertex
        {
            Pointf world{};
            float u{};
            float v{};
            float depth{};
        };
        const float clipDepth = nearPlane + 1e-3f;
        for (const auto& q : quads)
        {
            std::array<ClipVertex, 4> input{};
            int insideCount = 0;
            for (std::size_t k = 0; k < 4; ++k)
            {
                const Pointf wp{ q.wx[k], q.wy90[k], groundZ };
                const float d = depthOfPoint(wp);
                input[k] = { wp, q.u[k], q.v[k], d };
                if (d >= clipDepth)
                {
                    ++insideCount;
                }
            }
            if (insideCount == 0)
            {
                continue;
            }

            // Sutherland-Hodgman clip against linear depth >= clipDepth with exact 3D UV interpolation.
            std::array<ClipVertex, 6> clipped{};
            std::size_t outCount = 0;
            if (insideCount == 4)
            {
                for (std::size_t k = 0; k < 4; ++k)
                {
                    clipped[k] = input[k];
                }
                outCount = 4;
            }
            else
            {
                for (std::size_t k = 0; k < 4; ++k)
                {
                    const auto& a = input[k];
                    const auto& b = input[(k + 1) % 4];
                    const bool aIn = a.depth >= clipDepth;
                    const bool bIn = b.depth >= clipDepth;
                    if (aIn)
                    {
                        clipped[outCount++] = a;
                    }
                    if (aIn != bIn)
                    {
                        const float t = (clipDepth - a.depth) / (b.depth - a.depth);
                        clipped[outCount++] = {
                            {
                                a.world.x + (b.world.x - a.world.x) * t,
                                a.world.y + (b.world.y - a.world.y) * t,
                                groundZ,
                            },
                            a.u + (b.u - a.u) * t,
                            a.v + (b.v - a.v) * t,
                            clipDepth,
                        };
                    }
                }
            }
            if (outCount < 3)
            {
                continue;
            }

            std::array<SDL_FPoint, 6> screen{};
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
