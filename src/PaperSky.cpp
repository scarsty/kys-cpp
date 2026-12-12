#include "PaperSky.h"

#include "Engine.h"
#include "Random.h"
#include "TextureManager.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
SDL_FColor floatColor(Color c)
{
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f};
}

void drawBand(Engine* engine, int width, float top, float bottom, Color upper, Color lower)
{
    const auto a = floatColor(upper), b = floatColor(lower);
    const float right = static_cast<float>(width);
    const SDL_Vertex vertices[] = {
        {{0, top}, a, {}}, {{right, top}, a, {}}, {{right, bottom}, b, {}}, {{0, bottom}, b, {}}
    };
    constexpr int indices[] = {0, 1, 2, 2, 3, 0};
    SDL_RenderGeometry(engine->getRenderer(), nullptr, vertices, 4, indices, 6);
}

// The cave ceiling hangs above the horizon; open-air ridges fade down into the mist.
void drawRidge(Engine* engine, int width, int height, float horizon, float yaw, float fov,
    Color edge, Color haze, bool ceiling)
{
    constexpr int segments = 64;
    std::array<SDL_Vertex, (segments + 1) * 2> vertices;
    std::array<int, segments * 6> indices;
    for (int i = 0; i <= segments; ++i)
    {
        const float t = float(i) / segments;
        const float angle = yaw + (t - 0.5f) * fov;
        const float ridge = 0.12f + 0.07f * std::sin(7 * angle) + 0.045f * std::cos(17 * angle)
            + 0.032f * std::abs(std::sin(37 * angle));
        const float crest = horizon - height * ridge;
        vertices[2 * i] = {{width * t, ceiling ? crest - height * .45f : crest}, floatColor(edge), {}};
        vertices[2 * i + 1] = {{width * t, ceiling ? crest : horizon + height * .05f}, floatColor(haze), {}};
        if (i < segments)
        {
            const int v = 2 * i;
            const std::array triangles{v, v + 1, v + 2, v + 1, v + 3, v + 2};
            std::ranges::copy(triangles, indices.begin() + 6 * i);
        }
    }
    SDL_RenderGeometry(engine->getRenderer(), nullptr, vertices.data(), static_cast<int>(vertices.size()),
        indices.data(), static_cast<int>(indices.size()));
}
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
    float horizonY, float yaw, float horizontalFov, Color tint) const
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

    // The mountains and their mist occupy the bottom quarter of the painting.
    // Fit the full source to the sky band and retain subpixel motion during orbit.
    SDL_SetTextureScaleMode(skyTexture, SDL_SCALEMODE_LINEAR);
    const float skyHeight = viewportHeight * .74f;
    const float sourceWidth = textureWidth * horizontalFov / (2.0f * Pi);
    float sourceX = std::fmod(yaw / (2.0f * Pi) * textureWidth - sourceWidth * .5f, float(textureWidth));
    if (sourceX < 0) sourceX += textureWidth;
    const float firstWidth = std::min(sourceWidth, textureWidth - sourceX);
    const float split = viewportWidth * (firstWidth / sourceWidth);
    renderTextureQuad(engine, skyTexture, 0, horizonY - skyHeight, split, skyHeight,
        sourceX, 0, firstWidth, float(textureHeight), tint);
    if (firstWidth < sourceWidth)
    {
        renderTextureQuad(engine, skyTexture, split, horizonY - skyHeight, viewportWidth - split, skyHeight,
            0, 0, sourceWidth - firstWidth, float(textureHeight), tint);
    }
}

void PaperSky::reset()
{
    yaw_ = 0.0f;
    yaw_initialized_ = false;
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

void PaperSky::renderCloudLayer(Engine* engine, int viewportWidth, int viewportHeight,
    float horizon, float pitch, float yaw, float horizontalFov, Color tint) const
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
        const float visibleHeight = cloudVisibleHeight(drawY, drawH, horizon, viewportHeight);
        if (visibleHeight <= 0)
        {
            continue;
        }

        const int alpha = std::clamp(static_cast<int>(cloud.alpha + std::sin(time * 0.35f + cloud.phase) * 5.0f), 0, 255);
        const float sourceY = (clippedTop - drawY) / std::max(1.0f, drawH) * tex->h;
        const float sourceH = visibleHeight / std::max(1.0f, drawH) * tex->h;
        auto cloudTint = tint;
        cloudTint.a = static_cast<uint8_t>(alpha * tint.a / 255);
        renderTextureQuad(engine, texture, drawX, clippedTop, drawW, visibleHeight,
            0.0f, sourceY, static_cast<float>(tex->w), sourceH, cloudTint);
    }
}

void PaperSky::render(Engine* engine, const Camera& camera, Pointf forward, KysChess::BattleAtmospherePreset preset)
{
    const int viewportWidth = static_cast<int>(camera.viewportWidth());
    const int viewportHeight = static_cast<int>(camera.viewportHeight());
    const auto mode = modeForPreset(preset);
    const auto sky = palette(mode);
    const bool night = mode == SkyMode::Moon;
    const bool mountains = night || mode == SkyMode::Peach;
    const float horizon = camera.horizonY();
    const Color mist = sky.horizon;
    engine->fillColor(mist, 0, 0, viewportWidth, viewportHeight, BLENDMODE_NONE);
    if (horizon <= 0) return;
    const float pitch = std::atan2(forward.z, std::hypot(forward.x, forward.y));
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
    drawBand(engine, viewportWidth, mountains ? 0.f : horizon - viewportHeight, horizon, sky.zenith, mist);
    if (mountains)
    {
        drawRidge(engine, viewportWidth, viewportHeight, horizon, yaw_, horizontalFov,
            night ? Color{32, 51, 104, 255} : Color{168, 153, 157, 255}, mist, false);
        drawRidge(engine, viewportWidth, viewportHeight, horizon + viewportHeight * .075f, yaw_ + 1.2f, horizontalFov,
            night ? Color{14, 33, 65, 255} : Color{91, 123, 126, 255}, mist, false);
        return;
    }
    if (mode == SkyMode::Cavern)
    {
        drawRidge(engine, viewportWidth, viewportHeight, horizon, yaw_, horizontalFov,
            sky.zenith, {20, 22, 30, 255}, true);
        return;
    }
    if (auto* panorama = texture())
        renderWrappedTexture(engine, panorama, viewportWidth, viewportHeight, horizon, yaw_, horizontalFov, sky.panoramaTint);
    renderCloudLayer(engine, viewportWidth, viewportHeight, horizon, pitch, yaw_, horizontalFov, sky.panoramaTint);
    drawBand(engine, viewportWidth, horizon - viewportHeight * sky.hazeHeight, horizon, {mist.r, mist.g, mist.b, 0}, mist);
}
