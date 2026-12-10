#ifndef KYS_SRC_PAPER_SKY_H
#define KYS_SRC_PAPER_SKY_H

#include "BattleAtmosphere.h"
#include "Engine.h"
#include "Point.h"
#include "Types.h"

#include <memory>
#include <vector>

class PaperSky
{
public:
    static constexpr float CameraFov = 60.0f;
    static constexpr const char* PanoramaGroup = "sky/paper-sky";

    void reset();
    void generateClouds();
    void render(Engine* engine, int viewportWidth, int viewportHeight,
        const Pointf& cameraPos, const Pointf& cameraCenter, KysChess::BattleAtmospherePreset preset);

    enum class SkyMode
    {
        Day,
        Dusk,
        Night,
        Dawn,
    };

    static constexpr SkyMode modeForPreset(KysChess::BattleAtmospherePreset preset)
    {
        using enum KysChess::BattleAtmospherePreset;
        switch (preset)
        {
        case SunsetRidge: return SkyMode::Dusk;
        case TreasureCavern: return SkyMode::Night;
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
    std::unique_ptr<Texture, decltype(&SDL_DestroyTexture)> gradient_{nullptr, SDL_DestroyTexture};
    int gradient_height_{};
    int gradient_source_height_{};
    std::vector<Cloud> clouds_;

    static float smoothStep(float edge0, float edge1, float value);
    static Color mixColor(Color from, Color to, float factor);
    float normalizeAngle(float angle) const;
    float horizontalFovRadians(int viewportWidth, int viewportHeight) const;
    int destinationHeight(int horizonY, int viewportHeight) const;
    static Texture* texture();
    void renderGradient(Engine* engine, int width, int height, int sourceHeight);
    void renderTextureQuad(Engine* engine, Texture* texture, float x, float y, float w, float h,
        float sourceX, float sourceY, float sourceW, float sourceH, Color color) const;
    void renderWrappedTexture(Engine* engine, Texture* skyTexture, int viewportWidth, int viewportHeight,
        int horizonY, float yaw, float horizontalFov) const;
    void renderCloudLayer(Engine* engine, int viewportWidth, int viewportHeight, int horizonY,
        float pitch, float yaw, float horizontalFov) const;
    void renderStars(Engine* engine, int viewportWidth, int viewportHeight, int horizonY,
        float yaw, float horizontalFov) const;
};

#endif // KYS_SRC_PAPER_SKY_H
