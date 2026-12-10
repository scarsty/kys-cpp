#include "PaperSky.h"

#include "Engine.h"
#include "Random.h"
#include "TextureManager.h"

#include <algorithm>
#include <array>
#include <cmath>

Color PaperSky::mixColor(Color from, Color to, float factor)
{
    factor = std::clamp(factor, 0.0f, 1.0f);
    auto mixChannel = [factor](uint8_t a, uint8_t b)
    {
        return static_cast<uint8_t>(a + (b - a) * factor);
    };
    return {
        mixChannel(from.r, to.r),
        mixChannel(from.g, to.g),
        mixChannel(from.b, to.b),
        mixChannel(from.a, to.a)
    };
}

float PaperSky::smoothStep(float edge0, float edge1, float value)
{
    if (edge1 <= edge0)
    {
        return value >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float PaperSky::normalizeAngle(float angle) const
{
    angle = std::fmod(angle + Pi, 2.0f * Pi);
    if (angle < 0)
    {
        angle += 2.0f * Pi;
    }
    return angle - Pi;
}

float PaperSky::horizontalFovRadians(int viewportWidth, int viewportHeight) const
{
    const float aspect = static_cast<float>(std::max(1, viewportWidth)) / std::max(1, viewportHeight);
    const float verticalFov = CameraFov * Pi / 180.0f;
    return 2.0f * std::atan(std::tan(verticalFov * 0.5f) * aspect);
}

int PaperSky::destinationHeight(int horizonY, int viewportHeight) const
{
    return std::clamp(static_cast<int>(horizonY / HorizonRatio),
        static_cast<int>(viewportHeight * 0.45f),
        static_cast<int>(viewportHeight * 1.18f));
}

Texture* PaperSky::texture()
{
    auto* textures = TextureManager::getInstance();
    if (textures->prepareTexture(PanoramaGroup, 0, false) != TextureManager::Availability::Ready)
    {
        return nullptr;
    }
    auto* panorama = textures->getTexture(PanoramaGroup, 0);
    if (!panorama || !panorama->hasImage) return nullptr;
    if (textures->prepareTexture(*panorama, false) != TextureManager::Availability::Ready)
    {
        return nullptr;
    }
    panorama->load();
    return panorama->getTexture();
}

void PaperSky::renderGradient(Engine* engine, int width, int height, int sourceHeight)
{
    auto* renderer = engine->getRenderer();
    if (!gradient_ || gradient_height_ != height || gradient_source_height_ != sourceHeight)
    {
        // Each row preserves the integer pixels of the original gradient bands so the sky backdrop blits in one draw.
        std::vector<Color> rows(height);
        const auto fill = [&](int start, int end, int gradientEnd, Color top, Color bottom, int bandHeight) {
            for (int row = start; row < end; row += bandHeight)
            {
                const int denominator = gradientEnd - start - 1;
                const float factor = denominator > 0 ? float(row - start) / denominator : 0.0f;
                std::fill_n(rows.begin() + row, std::min(bandHeight, end - row), mixColor(top, bottom, factor));
            }
        };
        if (sourceHeight == 0)
        {
            fill(0, height, height, {73, 133, 188, 255}, {91, 110, 83, 255}, 2);
        }
        else
        {
            struct Palette { Color zenith, mid, horizon; };
            constexpr std::array palettes{
                Palette{{54, 107, 169, 255}, {104, 157, 204, 255}, {176, 208, 228, 255}},
                Palette{{90, 54, 92, 255}, {148, 79, 91, 255}, {214, 132, 96, 255}},
                Palette{{6, 13, 34, 255}, {16, 26, 52, 255}, {31, 41, 68, 255}},
                Palette{{82, 100, 143, 255}, {151, 128, 152, 255}, {219, 166, 139, 255}}
            };
            const auto& palette = palettes[static_cast<std::size_t>(sky_mode_)];
            const int midY = std::clamp(static_cast<int>(sourceHeight * .58f), 1, height);
            fill(0, midY, midY, palette.zenith, palette.mid, 3);
            fill(midY, height, sourceHeight, palette.mid, palette.horizon, 3);
        }
        gradient_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 1, height));
        if (!gradient_ || !SDL_SetTextureScaleMode(gradient_.get(), SDL_SCALEMODE_NEAREST)
            || !SDL_SetTextureBlendMode(gradient_.get(), SDL_BLENDMODE_NONE)
            || !SDL_UpdateTexture(gradient_.get(), nullptr, rows.data(), sizeof(Color)))
        {
            gradient_.reset();
            for (int y = 0; y < height; ++y) engine->fillColor(rows[y], 0, y, width, 1, BLENDMODE_NONE);
            return;
        }
        gradient_height_ = height;
        gradient_source_height_ = sourceHeight;
    }
    const FRect dst{0, 0, float(width), float(height)};
    SDL_RenderTexture(renderer, gradient_.get(), nullptr, &dst);
}

void PaperSky::renderTextureQuad(Engine* engine, Texture* texture, float x, float y, float w, float h,
    float sourceX, float sourceY, float sourceW, float sourceH, Color color) const
{
    if (!engine || !texture || w <= 0 || h <= 0 || sourceW <= 0 || sourceH <= 0)
    {
        return;
    }

    const std::array<FPoint, 4> destination{
        FPoint{ x, y },
        FPoint{ x + w, y },
        FPoint{ x + w, y + h },
        FPoint{ x, y + h },
    };
    const std::array<FPoint, 4> source{
        FPoint{ sourceX, sourceY },
        FPoint{ sourceX + sourceW, sourceY },
        FPoint{ sourceX + sourceW, sourceY + sourceH },
        FPoint{ sourceX, sourceY + sourceH },
    };
    constexpr std::array<int, 6> indices{ 0, 1, 2, 2, 3, 0 };
    engine->renderTextureMesh(texture, destination, source, color, indices);
}

void PaperSky::renderWrappedTexture(Engine* engine, Texture* skyTexture, int viewportWidth, int viewportHeight,
    int horizonY, float yaw, float horizontalFov) const
{
    if (!engine || !skyTexture || viewportWidth <= 0 || viewportHeight <= 0)
    {
        return;
    }

    int textureWidth = 0;
    int textureHeight = 0;
    Engine::getTextureSize(skyTexture, textureWidth, textureHeight);
    if (textureWidth <= 0 || textureHeight <= 0)
    {
        return;
    }

    const int destHeight = destinationHeight(horizonY, viewportHeight);
    const int sourceWidth = std::clamp(static_cast<int>(textureWidth * horizontalFov / (2.0f * Pi)), 1, textureWidth);
    float sourceXFloat = std::fmod(yaw / (2.0f * Pi) * textureWidth - sourceWidth * 0.5f, static_cast<float>(textureWidth));
    if (sourceXFloat < 0)
    {
        sourceXFloat += textureWidth;
    }

    int sourceX = static_cast<int>(sourceXFloat);
    int remainingSourceWidth = sourceWidth;
    int destinationX = 0;
    while (remainingSourceWidth > 0)
    {
        const int sliceWidth = std::min(remainingSourceWidth, textureWidth - sourceX);
        const int destinationWidth = remainingSourceWidth == sliceWidth
            ? viewportWidth - destinationX
            : static_cast<int>(static_cast<float>(sliceWidth) / sourceWidth * viewportWidth);
        if (sliceWidth > 0 && destinationWidth > 0)
        {
            renderTextureQuad(engine, skyTexture, float(destinationX), 0, float(destinationWidth), float(destHeight),
                float(sourceX), 0, float(sliceWidth), float(textureHeight), panoramaTint());
        }
        remainingSourceWidth -= sliceWidth;
        destinationX += destinationWidth;
        sourceX = 0;
    }
}

void PaperSky::reset()
{
    yaw_ = 0.0f;
    yaw_initialized_ = false;
    gradient_.reset();
}

Color PaperSky::panoramaTint() const
{
    switch (sky_mode_)
    {
    case SkyMode::Dusk: return { 255, 180, 146, 172 };
    case SkyMode::Night: return { 83, 97, 147, 136 };
    case SkyMode::Dawn: return { 244, 212, 224, 190 };
    default: return { 255, 255, 255, 255 };
    }
}

void PaperSky::generateClouds()
{
    clouds_.clear();

    auto textureManager = TextureManager::getInstance();
    auto cloudGroup = textureManager->getTextureGroup("cloud");
    const int cloudTextureCount = cloudGroup ? cloudGroup->getTextureCount() : 0;
    if (cloudTextureCount <= 0)
    {
        return;
    }

    RandomDouble random;
    auto randomFloat = [&](float minValue, float maxValue)
    {
        return minValue + static_cast<float>(random.rand()) * (maxValue - minValue);
    };
    auto lerp = [](float from, float to, float factor)
    {
        return from + (to - from) * factor;
    };

    const int cloudCount = std::max(34 + random.rand_int(15), cloudTextureCount);
    const int textureOffset = random.rand_int(cloudTextureCount);
    clouds_.reserve(cloudCount);

    for (int i = 0; i < cloudCount; ++i)
    {
        const float angleStep = 2.0f * Pi / cloudCount;
        const float angle = -Pi + (i + randomFloat(-0.35f, 0.35f)) * angleStep;
        const float depth = std::clamp(static_cast<float>(random.rand()), 0.0f, 1.0f);
        const float depthCurve = smoothStep(0.0f, 1.0f, depth);
        float speed = lerp(0.00015f, 0.018f, depthCurve * depthCurve) * randomFloat(0.45f, 1.85f);
        if (random.rand() < 0.5)
        {
            speed = -speed;
        }

        Cloud cloud;
        cloud.texture_id = i < cloudTextureCount
            ? (i + textureOffset) % cloudTextureCount
            : random.rand_int(cloudTextureCount);
        cloud.angle = normalizeAngle(angle);
        cloud.y_ratio = std::clamp(lerp(0.04f, 0.72f, depthCurve) + randomFloat(-0.055f, 0.055f), 0.02f, 0.78f);
        cloud.width_ratio = std::clamp(lerp(0.0385f, 0.434f, depthCurve * depthCurve) * randomFloat(0.75f, 1.16f), 0.028f, 0.504f);
        cloud.alpha = static_cast<uint8_t>(std::clamp(static_cast<int>(lerp(30.0f, 220.0f, depthCurve) * randomFloat(0.78f, 1.15f)), 24, 232));
        cloud.parallax = std::clamp(lerp(0.46f, 1.45f, depthCurve) + randomFloat(-0.08f, 0.08f), 0.40f, 1.55f);
        cloud.drift_speed = speed;
        cloud.phase = randomFloat(0.0f, 2.0f * Pi);
        clouds_.push_back(cloud);
    }

    std::sort(clouds_.begin(), clouds_.end(),
        [](const Cloud& a, const Cloud& b)
        {
            return a.width_ratio < b.width_ratio;
        });
}

void PaperSky::renderCloudLayer(Engine* engine, int viewportWidth, int viewportHeight, int horizonY,
    float pitch, float yaw, float horizontalFov) const
{
    if (!engine || viewportWidth <= 0 || viewportHeight <= 0 || horizontalFov <= 0 || clouds_.empty())
    {
        return;
    }

    const float focal = viewportHeight * 0.5f / std::tan(CameraFov * Pi / 180.0f * 0.5f);
    const float margin = horizontalFov * 0.55f;
    const float time = static_cast<float>(Engine::getInstance()->presentedTicks() / 1000.0);
    auto* cloudGroup = TextureManager::getInstance()->getTextureGroup("cloud");
    const int cloudTextureCount = cloudGroup ? cloudGroup->getTextureCount() : 0;
    if (cloudTextureCount <= 0) return;

    for (const auto& cloud : clouds_)
    {
        const float delta = normalizeAngle(cloud.angle + time * cloud.drift_speed - yaw * cloud.parallax);
        if (delta < -horizontalFov * 0.5f - margin || delta > horizontalFov * 0.5f + margin)
        {
            continue;
        }

        auto tex = (cloud.texture_id >= 0 && cloud.texture_id < cloudTextureCount)
            ? cloudGroup->group_[cloud.texture_id]
            : nullptr;
        if (!tex)
        {
            continue;
        }
        tex->load();
        auto texture = tex->getTexture();
        if (!texture)
        {
            continue;
        }
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);

        const float drawW = viewportWidth * cloud.width_ratio;
        const float drawH = drawW * static_cast<float>(tex->h) / std::max(1.0f, static_cast<float>(tex->w));
        const float cloudElevation = std::clamp(31.0f - cloud.y_ratio * 38.0f, 6.0f, 30.0f) * Pi / 180.0f;
        const float verticalAngle = std::clamp(-pitch + cloudElevation, -1.35f, 1.35f);
        const float projectedY = viewportHeight * 0.5f - focal * std::tan(verticalAngle);
        const float drawX = viewportWidth * 0.5f + delta / horizontalFov * viewportWidth - drawW * 0.5f;
        const float drawY = projectedY - drawH * 0.48f + std::sin(time * 0.55f + cloud.phase) * drawH * 0.025f;
        const float clippedTop = std::max(0.0f, drawY);
        const float clippedBottom = std::min(static_cast<float>(viewportHeight), drawY + drawH);
        if (clippedBottom <= clippedTop)
        {
            continue;
        }

        const int alpha = std::clamp(static_cast<int>(cloud.alpha + std::sin(time * 0.35f + cloud.phase) * 5.0f), 0, 255);
        const float sourceY = (clippedTop - drawY) / std::max(1.0f, drawH) * tex->h;
        const float sourceH = (clippedBottom - clippedTop) / std::max(1.0f, drawH) * tex->h;
        auto tint = panoramaTint();
        tint.a = static_cast<uint8_t>(alpha);
        renderTextureQuad(engine, texture, drawX, clippedTop, drawW, clippedBottom - clippedTop,
            0.0f, sourceY, static_cast<float>(tex->w), sourceH, tint);
    }
}

void PaperSky::renderStars(Engine* engine, int viewportWidth, int viewportHeight, int horizonY,
    float yaw, float horizontalFov) const
{
    if (!engine || viewportWidth <= 0 || viewportHeight <= 0 || horizontalFov <= 0.0f)
    {
        return;
    }

    constexpr int StarCount = 96;
    const int starBottom = std::clamp(horizonY, static_cast<int>(viewportHeight * 0.12f), static_cast<int>(viewportHeight * 0.74f));
    for (int index = 0; index < StarCount; ++index)
    {
        const float angle = -Pi + (index + 0.37f * std::sin(index * 12.9898f)) * (2.0f * Pi / StarCount);
        const float delta = normalizeAngle(angle - yaw);
        if (delta < -horizontalFov * 0.55f || delta > horizontalFov * 0.55f)
        {
            continue;
        }
        float heightFactor = std::fmod(std::sin(index * 78.233f) * 43758.5453f, 1.0f);
        if (heightFactor < 0.0f)
        {
            heightFactor += 1.0f;
        }
        const int x = static_cast<int>(viewportWidth * 0.5f + delta / horizontalFov * viewportWidth);
        const int y = static_cast<int>(12 + heightFactor * std::max(1, starBottom - 24));
        const int size = index % 7 == 0 ? 2 : 1;
        const uint8_t alpha = static_cast<uint8_t>(110 + (index * 37) % 110);
        engine->fillColor({ 235, 240, 255, alpha }, x, y, size, size, BLENDMODE_BLEND);
    }
}

void PaperSky::render(Engine* engine, int viewportWidth, int viewportHeight,
    const Pointf& cameraPos, const Pointf& cameraCenter, KysChess::BattleAtmospherePreset preset)
{
    if (!engine || viewportWidth <= 0 || viewportHeight <= 0)
    {
        return;
    }

    const auto mode = modeForPreset(preset);
    if (sky_mode_ != mode)
    {
        sky_mode_ = mode;
        gradient_.reset();
    }

    Pointf forward = cameraCenter - cameraPos;
    float horizontalLength = std::sqrt(forward.x * forward.x + forward.y * forward.y);
    if (horizontalLength < 0.001f)
    {
        horizontalLength = 0.001f;
    }
    const float pitch = std::atan2(forward.z, horizontalLength);
    const float focal = viewportHeight * 0.5f / std::tan(CameraFov * Pi / 180.0f * 0.5f);
    int horizonY = static_cast<int>(viewportHeight * 0.5f + focal * std::tan(pitch));
    horizonY = std::clamp(horizonY, static_cast<int>(viewportHeight * 0.08f), static_cast<int>(viewportHeight * 0.74f));

    const float skyYaw = -std::atan2(forward.y, forward.x);
    if (!yaw_initialized_)
    {
        yaw_ = skyYaw;
        yaw_initialized_ = true;
    }
    else
    {
        yaw_ += normalizeAngle(skyYaw - yaw_);
    }

    const float horizontalFov = horizontalFovRadians(viewportWidth, viewportHeight);
    auto* skyTexture = texture();
    const int gradientHeight = skyTexture && mode == SkyMode::Day ? 0
        : std::max(viewportHeight, destinationHeight(horizonY, viewportHeight));
    renderGradient(engine, viewportWidth, viewportHeight, gradientHeight);
    if (skyTexture)
    {
        renderWrappedTexture(engine, skyTexture, viewportWidth, viewportHeight, horizonY, yaw_, horizontalFov);
    }
    if (mode == SkyMode::Night) renderStars(engine, viewportWidth, viewportHeight, horizonY, yaw_, horizontalFov);
    renderCloudLayer(engine, viewportWidth, viewportHeight, horizonY, pitch, yaw_, horizontalFov);
}
