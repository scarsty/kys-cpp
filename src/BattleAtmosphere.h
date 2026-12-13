#ifndef KYS_SRC_BATTLE_ATMOSPHERE_H
#define KYS_SRC_BATTLE_ATMOSPHERE_H

#include "BiomeKit.h"
#include "Color.h"
#include "Point.h"
#include "TextureUpload.h"

#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <array>
#include <cmath>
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
    MistyMountainRain,
    SunsetRidge,
    PalaceFinale,
    BambooHermitage,
    PeachValley,
    StarTerrace,
    SanctumGorge,
};

enum class BattleWeatherKind : std::uint8_t
{
    CourtyardMotesAndLeaves,
    ForestLeaves,
    SnowFlurries,
    CavernDust,
    TempleIncense,
    MountainMistRain,
};

struct BattleAtmosphereDynamicState
{
    // Smooth live weather factors derived from timeSeconds (zero clock-reset discontinuities).
    float sunlightFactor = 1.0f;    // [0.40, 1.25] coupled to passing clouds (modulates shadows & sunbeams)
    float cloudCover = 0.5f;        // [0.0, 1.0] overcast intensity for passing cloud bands
    float windGust = 1.0f;          // [0.65, 1.85] periodic breeze surge for leaves/snow/rain
    float windDisplacement = 0.0f;  // Exact bounded antiderivative of (windGust - mean) for smooth gust advection
    float rainIntensity = 0.0f;     // [0.0, 1.0] live rainfall weight (for mountain rain profiles)
};

// Azimuth points toward the light in the Paper world XY plane (+X right, +Y down-map).
// Elevation is measured above that plane, with +Z up.
struct BattleSunLight
{
    BattleSunLight(float azimuthDegrees = 214.0f, float elevationDegrees = 42.0f);
    const Pointf& direction() const { return direction_; }
    float elevationDegrees() const { return elevation_; }
    SDL_FPoint worldShadowPerZ() const;
    SDL_FPoint classicShadowPerZ() const;
    SDL_FPoint gridShadow(float height) const;
    std::array<int, 3> directionKey() const;

private:
    Pointf direction_{};
    float elevation_{};
};

struct BattleAtmosphereProfile
{
    BattleSunLight sun{};
    BattleAtmospherePreset preset = BattleAtmospherePreset::SunlitCourtyard;
    BattleWeatherKind weather = BattleWeatherKind::CourtyardMotesAndLeaves;
    CaveStyle caveStyle = CaveStyle::Torch;

    SDL_Color castShadowColor{ 14, 22, 38, 255 };
    std::uint8_t tallWallShadowAlpha = 108;
    std::uint8_t lowWallShadowAlpha = 78;
    std::uint8_t treeShadowAlpha = 104;
    std::uint8_t propShadowAlpha = 88;

    std::optional<Color> indoorFill;
    SDL_Color cloudSunColor{ 255, 253, 246, 255 };
    SDL_Color cloudShadeColor{ 188, 198, 218, 255 };
    float cloudStrength = 0.55f;
    float cloudScrollX = 16.0f;
    float cloudScrollY = 7.0f;

    // Warm fixture spill is stronger under a cool or low ambient key.
    std::uint8_t lampAlpha = 32;
    SDL_Color sunShaftColor{ 255, 242, 208, 255 };
    std::uint8_t sunShaftAlpha = 24;

    bool enableDynamicWeatherCycle = true;
    int particleCount = 20;
};

enum class BattleShadowShape : std::uint8_t
{
    RadialEllipse,
    WallStrip,
};

enum class BattleShadowLayout : std::uint8_t
{
    ClassicIsometric,
    Paper25D,
};

enum class StageLight : std::uint8_t { None, Canopy, Lantern, Starlight, PalaceLamp, Hearth, Lattice, Vent };

struct BattleCastShadow
{
    BattleShadowShape shape = BattleShadowShape::RadialEllipse;
    // RadialEllipse: center (gridX, gridY) and half-extents (halfGridX, halfGridY).
    float gridX{};
    float gridY{};
    float halfGridX{};
    float halfGridY{};
    // WallStrip: base edge (edgeX0, edgeY0)..(edgeX1, edgeY1) extruded by (castDx, castDy) in grid space.
    float edgeX0{};
    float edgeY0{};
    float edgeX1{};
    float edgeY1{};
    float castDx{};
    float castDy{};
    float elevationPx{};
    std::uint8_t alpha{};
    bool uniformBaseAlpha = false;
    // A shoulder can meet a blocker at different distances along its two boundary rays.
    float tipScale0 = 1.0f;
    float tipScale1 = 1.0f;
    bool canopy{};
    StageLight light{};
};

// A coarse, world-anchored receiver mask. Only architecture and tree canopies
// contribute, never a fighter's own silhouette or the contact under its feet.
class BattleShadeField
{
public:
    void rebuild(std::span<const BattleCastShadow> shadows, const BattleAtmosphereProfile& profile);
    float sample(Pointf world) const;

private:
    std::vector<float> coverage_;
};

// One full map in Classic pixels. Cloud shadows travel outside; the indoor
// exposure field stays fixed to the floor plan. Both cameras sample this space.
struct BattleAmbientLayer
{
    static constexpr float width = BiomeKitScenePlan::kGridSize * 72.f;
    static constexpr float height = width * .5f;
    SDL_FPoint scroll{};
    SDL_FColor tint{1, 1, 1, 1};
    bool repeat = true;
    SDL_FColor sample(std::span<const std::uint8_t> rgba, Pointf world, float opacity = 1.0f) const;
};

// Terrain-clamped world-space ground quad shared by Classic 2D and Paper 2.5D projection.
struct BattleGroundQuad
{
    std::array<float, 4> wx{};
    std::array<float, 4> wy90{};
    std::array<float, 4> u{};
    std::array<float, 4> v{};
    SDL_FColor color{};
    float topAlphaScale = 1.0f;
    float topZ{}; // A light shaft rises from its footprint. Ordinary ground quads stay flat.
    float bottomZ{};
};

// Classic 2D sprite caster projected as a real sheared ground silhouette into the non-stacking shadow buffer.
struct BattleSilhouetteCaster
{
    SDL_Texture* texture{};
    SDL_Rect srcRect{};
    float footX{};
    float footY{};
    float dx{};
    float dy{};
    float scaledW{};
    float scaledH{};
    float opacity = 1.0f;
    float contentW{};
    float contentH{};
    float contactRadius{};
    float contactOpacity{};
    bool clampRootToGround{};
    float altitude{};
    float groundSlope{};
};

// Paper 2.5D upright billboard caster projected along the 3D sun vector onto the terrain plane.
struct BattlePaperSilhouetteCaster
{
    SDL_Texture* texture{};
    SDL_Rect srcRect{};
    Pointf anchor{};
    Pointf paperRight{};
    float left{};
    float right{};
    float top{};
    float bottom{};
    float opacity = 1.0f;
    float contactRadius{};
    float contentW{};
    float contentH{};
    float contactOpacity{};
    bool clampRootToGround{};
};

struct PaperClipVertex
{
    Pointf world{};
    float u{};
    float v{};
    float depth{};
    float alphaScale = 1.0f;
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
                std::lerp(a.alphaScale, b.alphaScale, t),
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

// Clips an indexed triangle mesh with dual vertex colors (diffuse + scatter) against linear depth >= clipDepth
// and projects only surviving in-front vertices to screen space.
template <typename ColorT, typename ProjectFn>
inline void clipLitMeshToNearPlane(
    std::span<const Pointf> world,
    std::span<const float> depths,
    std::span<const SDL_FPoint> source,
    std::span<const std::type_identity_t<ColorT>> diffuse,
    std::span<const std::type_identity_t<ColorT>> scatter,
    std::span<const int> indices,
    float clipDepth,
    ProjectFn&& projectPoint,
    std::vector<SDL_FPoint>& outDestination,
    std::vector<SDL_FPoint>& outSource,
    std::vector<ColorT>& outDiffuse,
    std::vector<ColorT>& outScatter,
    std::vector<int>& outIndices)
{
    outDestination.clear();
    outSource.clear();
    outDiffuse.clear();
    outScatter.clear();
    outIndices.clear();

    struct LitClipVertex
    {
        Pointf world{};
        SDL_FPoint uv{};
        ColorT diffuse{};
        ColorT scatter{};
        float depth{};
    };
    auto lerpU8 = [](std::uint8_t a, std::uint8_t b, float t) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::clamp(std::lround(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t), 0L, 255L));
    };
    auto lerpColor = [&](ColorT a, ColorT b, float t) -> ColorT {
        return {
            lerpU8(a.r, b.r, t),
            lerpU8(a.g, b.g, t),
            lerpU8(a.b, b.b, t),
            lerpU8(a.a, b.a, t),
        };
    };

    std::array<LitClipVertex, 4> clipped{};
    for (std::size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        const std::array<std::size_t, 3> tri{
            static_cast<std::size_t>(indices[t]),
            static_cast<std::size_t>(indices[t + 1]),
            static_cast<std::size_t>(indices[t + 2]),
        };
        const std::array<LitClipVertex, 3> input{
            LitClipVertex{ world[tri[0]], source[tri[0]], diffuse[tri[0]], scatter[tri[0]], depths[tri[0]] },
            LitClipVertex{ world[tri[1]], source[tri[1]], diffuse[tri[1]], scatter[tri[1]], depths[tri[1]] },
            LitClipVertex{ world[tri[2]], source[tri[2]], diffuse[tri[2]], scatter[tri[2]], depths[tri[2]] },
        };
        int insideCount = 0;
        for (const auto& v : input)
        {
            if (v.depth >= clipDepth) ++insideCount;
        }
        if (insideCount == 0)
        {
            continue;
        }

        std::size_t outCount = 0;
        if (insideCount == 3)
        {
            clipped[0] = input[0];
            clipped[1] = input[1];
            clipped[2] = input[2];
            outCount = 3;
        }
        else
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto& a = input[k];
                const auto& b = input[(k + 1) % 3];
                const bool aIn = a.depth >= clipDepth;
                const bool bIn = b.depth >= clipDepth;
                if (aIn)
                {
                    clipped[outCount++] = a;
                }
                if (aIn != bIn)
                {
                    const float frac = (clipDepth - a.depth) / (b.depth - a.depth);
                    clipped[outCount++] = {
                        {
                            a.world.x + (b.world.x - a.world.x) * frac,
                            a.world.y + (b.world.y - a.world.y) * frac,
                            a.world.z + (b.world.z - a.world.z) * frac,
                        },
                        {
                            a.uv.x + (b.uv.x - a.uv.x) * frac,
                            a.uv.y + (b.uv.y - a.uv.y) * frac,
                        },
                        lerpColor(a.diffuse, b.diffuse, frac),
                        lerpColor(a.scatter, b.scatter, frac),
                        clipDepth,
                    };
                }
            }
        }
        if (outCount < 3)
        {
            continue;
        }

        const int base = static_cast<int>(outDestination.size());
        for (std::size_t k = 0; k < outCount; ++k)
        {
            outDestination.push_back(projectPoint(clipped[k].world));
            outSource.push_back(clipped[k].uv);
            outDiffuse.push_back(clipped[k].diffuse);
            outScatter.push_back(clipped[k].scatter);
        }
        for (std::size_t k = 1; k + 1 < outCount; ++k)
        {
            outIndices.push_back(base);
            outIndices.push_back(base + static_cast<int>(k));
            outIndices.push_back(base + static_cast<int>(k + 1));
        }
    }
}

class BattleAtmosphere
{
public:
    static constexpr int kShadowTextureW = 128;
    static constexpr int kShadowTextureH = 64;
    static constexpr int kShadowTextureSize = 64;
    static constexpr int kAmbientTextureSize = 256;
    static constexpr int kSunShaftTextureW = 64;
    static constexpr int kSunShaftTextureH = 256;
    static constexpr int kWeatherAtlasGlyphs = 5;
    static constexpr int kWeatherAtlasW = 80;
    static constexpr int kWeatherAtlasH = 16;
    // Custom SDL3 blend modes for the non-stacking offscreen shadow buffer:
    // - Accum: alpha = max(srcA, dstA), RGB = 0 so overlapping partial penumbras never double-darken.
    // - Tint / Lift: resolve (0, 0, 0, cov) into (cov * tint + (1 - cov) * 255, 255) for one SDL_BLENDMODE_MOD pass.
    static SDL_BlendMode shadowMaskAccumBlend()
    {
        static const SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ZERO,
            SDL_BLENDFACTOR_ZERO,
            SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ONE,
            SDL_BLENDFACTOR_ONE,
            SDL_BLENDOPERATION_MAXIMUM);
        return mode;
    }

    static SDL_BlendMode shadowMaskTintBlend()
    {
        static const SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_DST_ALPHA,
            SDL_BLENDFACTOR_ZERO,
            SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ZERO,
            SDL_BLENDFACTOR_ONE,
            SDL_BLENDOPERATION_ADD);
        return mode;
    }

    static SDL_BlendMode shadowMaskLiftBlend()
    {
        static const SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE_MINUS_DST_ALPHA,
            SDL_BLENDFACTOR_ONE,
            SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ONE,
            SDL_BLENDFACTOR_ZERO,
            SDL_BLENDOPERATION_ADD);
        return mode;
    }

    static BattleAtmosphereProfile profileForBattlefield(int battlefieldId);
    static BattleAtmosphereProfile profileForBattlefield(
        const ChessBattlefieldDefinition& battlefield,
        BiomeThemeOverride theme = BiomeThemeOverride::None,
        bool milestone = false);
    static BattleAtmosphereProfile profileForSubMap(
        int submapId,
        BiomeThemeOverride theme = BiomeThemeOverride::None,
        bool milestone = false);
    static BattleAtmosphereDynamicState evaluateDynamicState(
        const BattleAtmosphereProfile& profile,
        double timeSeconds);
    static SDL_Color computeDynamicShadowTint(
        const BattleAtmosphereProfile& profile,
        float sunlightFactor);
    static float silhouetteOpacity(BiomeKitSpriteRef ref, const BattleAtmosphereProfile& profile);
    static Color applySpriteLight(Color base, SDL_FColor cloud, float shade, SDL_Color shadowTint);
    static Color caveRockLight(Color base, CaveStyle style);
    static Color caveCapLight(Color rock);
    static Color springReflection(Color base, Pointf world, std::span<const Point> pools, double timeSeconds);
    static BattleAmbientLayer ambientLayer(const BattleAtmosphereProfile& profile, double timeSeconds, float cover);

    // Scans the visible grid once per camera cell / viewport change and collects directional ground cast shadows.
    static void buildCastShadows(
        const BiomeKitScenePlan& plan,
        const BattleAtmosphereProfile& profile,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::vector<BattleCastShadow>& outShadows,
        std::span<const std::int16_t> buildingHeights = {},
        int heightPixelScale = 0,
        BattleShadowLayout layout = BattleShadowLayout::ClassicIsometric);

    // Builds terrain-clamped [0, 64] x [0, 64] world-space ground quads (shared between Classic & Paper 2.5D).
    // When maskMode is true, emits pure black coverage alpha for non-stacking offscreen shadow-buffer compositing.
    static void buildCastShadowQuads(
        std::span<const BattleCastShadow> shadows,
        const BattleAtmosphereProfile& profile,
        std::vector<BattleGroundQuad>& outQuads,
        float shadowIntensityScale = 1.0f,
        bool useSilhouettes = false,
        bool maskMode = false);

    // Builds a Classic 2D silhouette caster anchored to the sprite's solid ground footprint and isometric baseline.
    static BattleSilhouetteCaster makeClassicSilhouetteCaster(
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
        float contactRadius = 0.0f,
        float contactOpacity = 0.0f,
        bool animatedActor = false,
        float altitude = 0.0f);

    // Projects a real Classic 2D sprite silhouette onto the ground plane into the non-stacking shadow buffer.
    static void appendClassicSilhouetteQuad(
        const BattleSunLight& sun,
        const BattleSilhouetteCaster& caster,
        bool radial,
        float texW,
        float texH,
        float viewW,
        float viewH,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    // Emits a grounded foot contact shadow in Classic 2D screen space (maskMode=true merges into the non-stacking shadow buffer).
    static void appendClassicContactShadowQuad(
        const BattleSilhouetteCaster& caster,
        float viewW,
        float viewH,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices,
        bool maskMode = false);

    // Projects a Paper 2.5D billboard silhouette onto the terrain plane along the 3D sun direction.
    static BattleGroundQuad paperContactShadow(const BattlePaperSilhouetteCaster& caster, bool maskMode = false);
    static bool buildPaperSilhouetteQuad(
        const BattleSunLight& sun,
        const BattlePaperSilhouetteCaster& caster,
        bool radial,
        float texW,
        float texH,
        BattleGroundQuad& outQuad);

    static StageLight fixtureLight(BiomeKitSpriteRef ref);
    static Pointf beaconAnchor(const BiomeKitCellLayers& support, Point spill, BattleShadowLayout layout);
    static float lampFlicker(CaveStyle style, Point cell, double timeSeconds);
    static void appendSceneLights(const BiomeKitScenePlan& plan, BattleShadowLayout layout,
        const BattleAtmosphereProfile& profile, double timeSeconds,
        std::vector<BattleGroundQuad>& pools, std::vector<BattleGroundQuad>& shafts);
    static void buildCaveDetails(const BiomeKitScenePlan& plan, BattleShadowLayout layout,
        const BattleAtmosphereProfile& profile, double timeSeconds, Pointf viewRight, std::vector<BattleGroundQuad>& details);

    static void buildStageLights(std::span<const BattleCastShadow> casters, const BattleAtmosphereProfile& profile,
        double timeSeconds, std::vector<BattleGroundQuad>& pools, std::vector<BattleGroundQuad>& shafts);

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
            std::array<PaperClipVertex, 4> boundary{};
            float minDepth = 1e30f;
            float maxDepth = -1e30f;
            for (std::size_t k = 0; k < 4; ++k)
            {
                corners[k] = { q.wx[k], q.wy90[k], groundZ + (k < 2 ? q.topZ : q.bottomZ) };
                const float d = depthOfPoint(corners[k]);
                boundary[k] = {corners[k], q.u[k], q.v[k], d};
                minDepth = std::min(minDepth, d);
                maxDepth = std::max(maxDepth, d);
            }
            if (maxDepth < clipDepth)
            {
                continue;
            }

            std::array<PaperClipVertex, 6> clipped{};
            const auto boundaryCount = clipQuadToNearPlane(boundary, clipDepth, clipped);
            int commonOutside = 15;
            for (std::size_t k = 0; k < boundaryCount && commonOutside; ++k)
            {
                const auto p = projectPoint(clipped[k].world);
                commonOutside &= (p.x < 0 ? 1 : 0) | (p.x > viewW ? 2 : 0)
                    | (p.y < 0 ? 4 : 0) | (p.y > viewH ? 8 : 0);
            }
            if (commonOutside) continue;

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
                    groundZ + std::lerp(q.topZ, q.bottomZ, t),
                };
                return {
                    wp,
                    q.u[0] * w00 + q.u[1] * w10 + q.u[2] * w11 + q.u[3] * w01,
                    q.v[0] * w00 + q.v[1] * w10 + q.v[2] * w11 + q.v[3] * w01,
                    depthOfPoint(wp),
                    std::lerp(q.topAlphaScale, 1.0f, t),
                };
            };

            // The maximum subdivision is eight cells along either axis.
            std::array<PaperClipVertex, 81> grid;
            std::array<SDL_FPoint, 81> projected;
            const int stride = gridN + 1;
            for (int row = 0; row <= gridN; ++row)
                for (int col = 0; col <= gridN; ++col)
                {
                    const int i = row * stride + col;
                    grid[i] = evalGridPoint(col, row);
                    if (grid[i].depth >= clipDepth)
                    {
                        const auto p = projectPoint(grid[i].world);
                        projected[i] = {p.x, p.y};
                    }
                }
            std::array<SDL_FPoint, 6> screen{};
            for (int row = 0; row < gridN; ++row)
            {
                for (int col = 0; col < gridN; ++col)
                {
                    const int i = row * stride + col;
                    const std::array<int, 4> cell{i, i + 1, i + stride + 1, i + stride};
                    const std::array<PaperClipVertex, 4> subQuad{
                        grid[cell[0]], grid[cell[1]], grid[cell[2]], grid[cell[3]]
                    };
                    const bool inside = std::ranges::all_of(subQuad, [&](const auto& p) { return p.depth >= clipDepth; });
                    const auto* polygon = inside ? subQuad.data() : clipped.data();
                    const std::size_t outCount = inside ? 4 : clipQuadToNearPlane(subQuad, clipDepth, clipped);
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
                        if (inside)
                            screen[k] = projected[cell[k]];
                        else
                        {
                            const auto p = projectPoint(polygon[k].world);
                            screen[k] = {p.x, p.y};
                        }
                        const auto proj = screen[k];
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
                        auto color = q.color;
                        color.a *= polygon[k].alphaScale;
                        vertices.push_back({ screen[k], color, { polygon[k].u, polygon[k].v } });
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

    static void appendAmbientGeometry(
        const BattleAmbientLayer& layer,
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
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
    static std::vector<std::uint8_t> generateRoomLightRgba(const BiomeKitScenePlan& plan, const BattleAtmosphereProfile& profile);
    static std::vector<std::uint8_t> generateSunShaftRgba();
    static std::vector<std::uint8_t> generateWeatherAtlasRgba();
};

}    // namespace KysChess

#endif // KYS_SRC_BATTLE_ATMOSPHERE_H
