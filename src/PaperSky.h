#ifndef KYS_SRC_PAPER_SKY_H
#define KYS_SRC_PAPER_SKY_H

#include "BattleAtmosphere.h"
#include "Camera.h"
#include "Engine.h"
#include "Point.h"
#include "Types.h"

#include <algorithm>
#include <vector>

class PaperSky
{
public:
    static constexpr float CameraFov = 60.0f;
    static constexpr const char* PanoramaGroup = "sky/paper-sky";

    void reset();
    void generateClouds();
    void render(Engine* engine, const Camera& camera, Pointf forward, KysChess::BattleAtmospherePreset preset);

    static constexpr float cloudVisibleHeight(float top, float height, float horizon, int viewportHeight)
    {
        const float bottom = std::min({top + height, horizon, static_cast<float>(viewportHeight)});
        return std::max(0.0f, bottom - std::max(0.0f, top));
    }

    enum class SkyMode
    {
        Day,
        Spring,
        Winter,
        Mist,
        Dusk,
        Palace,
        Cavern,
        Peach,
        Moon,
        Gorge,
    };

    static constexpr Color horizonColor(SkyMode mode)
    {
        return palette(mode).horizon;
    }

    static constexpr SkyMode modeForPreset(KysChess::BattleAtmospherePreset preset)
    {
        using enum KysChess::BattleAtmospherePreset;
        switch (preset)
        {
        case BambooHermitage: return SkyMode::Spring;
        case SnowMountain: return SkyMode::Winter;
        case MistyMountainRain: return SkyMode::Mist;
        case SunsetRidge: return SkyMode::Dusk;
        case PalaceFinale: return SkyMode::Palace;
        case TreasureCavern: return SkyMode::Cavern;
        case PeachValley: return SkyMode::Peach;
        case StarTerrace: return SkyMode::Moon;
        case SanctumGorge: return SkyMode::Gorge;
        default: return SkyMode::Day;
        }
    }

private:
    struct SkyPalette
    {
        Color horizon;
        Color zenith;
        Color panoramaTint{};
        float hazeHeight{};
    };

    static constexpr SkyPalette palette(SkyMode mode)
    {
        // The tint's alpha lets the underlying gradient through the painted mountains.
        switch (mode)
        {
        case SkyMode::Day:    return {{176, 208, 228, 255}, {54, 107, 169, 255}, {255, 255, 255, 255}, .13f};
        case SkyMode::Spring: return {{205, 231, 208, 255}, {74, 137, 159, 255}, {252, 255, 225, 204}, .14f};
        case SkyMode::Winter: return {{218, 232, 249, 255}, {91, 124, 175, 255}, {206, 229, 255, 154}, .19f};
        case SkyMode::Mist:   return {{159, 202, 196, 255}, {50, 99, 117, 255}, {175, 219, 211, 143}, .24f};
        case SkyMode::Dusk:   return {{247, 179, 113, 255}, {116, 66, 103, 255}, {255, 189, 146, 157}, .15f};
        case SkyMode::Palace: return {{226, 123, 92, 255}, {69, 37, 86, 255}, {241, 146, 144, 120}, .14f};
        case SkyMode::Cavern: return {{31, 34, 42, 255}, {8, 9, 15, 255}};
        case SkyMode::Peach:  return {{255, 216, 179, 255}, {151, 183, 192, 255}};
        case SkyMode::Moon:   return {{61, 97, 149, 255}, {10, 17, 52, 255}};
        case SkyMode::Gorge:  return {{62, 99, 115, 255}, {11, 21, 42, 255}, {82, 127, 151, 163}, .20f};
        }
        return {};
    }

    struct Cloud
    {
        int texture_id = 0;
        float angle = 0.0f;
        float y_ratio = 0.0f;
        float width_ratio = 0.0f;
        uint8_t alpha = 255;
        float parallax = 1.0f;
        float drift_speed = 0.0f;
        float phase = 0.0f;
    };

    static constexpr float Pi = 3.14159265358979323846f;

    float yaw_ = 0.0f;
    bool yaw_initialized_ = false;
    std::vector<Cloud> clouds_;

    static float smoothStep(float edge0, float edge1, float value);
    float normalizeAngle(float angle) const;
    float horizontalFovRadians(int viewportWidth, int viewportHeight) const;
    static Texture* texture();
    void renderTextureQuad(Engine* engine, Texture* texture, float x, float y, float w, float h,
        float sourceX, float sourceY, float sourceW, float sourceH, Color color) const;
    void renderWrappedTexture(Engine* engine, Texture* skyTexture, int viewportWidth, int viewportHeight,
        float horizonY, float yaw, float horizontalFov, Color tint) const;
    void renderCloudLayer(Engine* engine, int viewportWidth, int viewportHeight,
        float horizon, float pitch, float yaw, float horizontalFov, Color tint) const;
};

#endif // KYS_SRC_PAPER_SKY_H
