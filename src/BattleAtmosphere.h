#pragma once

#include "BiomeKit.h"
#include "Point.h"

#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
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
    float worldX{};
    float worldY{};
    float halfWidth{};
    float halfHeight{};
    std::uint8_t alpha{};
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

    // Scans the visible grid once per camera cell change and collects directional ground cast shadows.
    static void buildCastShadows(
        const BiomeKitScenePlan& plan,
        const BattleAtmosphereProfile& profile,
        Point cameraCell,
        int viewWidthRegion,
        int viewSumRegion,
        std::vector<BattleCastShadow>& outShadows);

    static void appendCastShadowGeometry(
        std::span<const BattleCastShadow> shadows,
        const BattleAtmosphereProfile& profile,
        float baseWorldX,
        float baseWorldY,
        float dstOffsetX,
        float dstOffsetY,
        float viewW,
        float viewH,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    static void appendCloudShadowGeometry(
        const BattleAtmosphereProfile& profile,
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
        float timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    static void appendSunShaftGeometry(
        const BattleAtmosphereProfile& profile,
        float viewW,
        float viewH,
        float timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    static void appendCavernTorchGeometry(
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
        float timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    static void appendWeatherParticleGeometry(
        const BattleAtmosphereProfile& profile,
        float viewW,
        float viewH,
        float worldOriginX,
        float worldOriginY,
        float timeSeconds,
        std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices);

    // One-time procedural RGBA8888 texture generators (zero external asset weight).
    static std::vector<std::uint8_t> generateSoftShadowRgba();
    static std::vector<std::uint8_t> generateCloudShadowRgba(const BattleAtmosphereProfile& profile);
    static std::vector<std::uint8_t> generateSunShaftRgba();
    static std::vector<std::uint8_t> generateWeatherAtlasRgba();
};

}    // namespace KysChess
