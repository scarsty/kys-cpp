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
        Dusk,
        Cavern,
        Dawn,
    };

    static constexpr Color horizonColor(SkyMode mode)
    {
        switch (mode)
        {
        case SkyMode::Day: return {176, 208, 228, 255};
        case SkyMode::Dusk: return {214, 132, 96, 255};
        case SkyMode::Dawn: return {219, 166, 139, 255};
        case SkyMode::Cavern: return {31, 34, 42, 255};
        }
        return {};
    }

    static constexpr SkyMode modeForPreset(KysChess::BattleAtmospherePreset preset)
    {
        using enum KysChess::BattleAtmospherePreset;
        switch (preset)
        {
        case SunsetRidge: return SkyMode::Dusk;
        case TreasureCavern: return SkyMode::Cavern;
        case MistyMountainRain: return SkyMode::Dawn;
        default: return SkyMode::Day;
        }
    }

private:
    Color panoramaTint() const;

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
    static constexpr float HorizonRatio = 0.74f;

    float yaw_ = 0.0f;
    bool yaw_initialized_ = false;
    SkyMode sky_mode_ = SkyMode::Day;
    std::vector<Cloud> clouds_;

    static float smoothStep(float edge0, float edge1, float value);
    float normalizeAngle(float angle) const;
    float horizontalFovRadians(int viewportWidth, int viewportHeight) const;
    static Texture* texture();
    void renderTextureQuad(Engine* engine, Texture* texture, float x, float y, float w, float h,
        float sourceX, float sourceY, float sourceW, float sourceH, Color color) const;
    void renderWrappedTexture(Engine* engine, Texture* skyTexture, int viewportWidth, int viewportHeight,
        int horizonY, float yaw, float horizontalFov) const;
    void renderCloudLayer(Engine* engine, int viewportWidth, int viewportHeight,
        float horizon, float pitch, float yaw, float horizontalFov) const;
};

#endif // KYS_SRC_PAPER_SKY_H
