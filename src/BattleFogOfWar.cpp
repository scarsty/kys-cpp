#include "BattleFogOfWar.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace
{
float falloff(float t)
{
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

float lengthSquared(Pointf d)
{
    return d.x * d.x + d.y * d.y + d.z * d.z;
}
}

void BattleFogOfWar::reset(int cells, float cellSize, std::vector<std::uint8_t> blockers)
{
    assert(cells > 0 && cellSize > 0);
    assert(blockers.size() == static_cast<std::size_t>((cells + 1) * (cells + 1)));
    cells_ = cells;
    cellSize_ = cellSize;
    blockers_ = std::move(blockers);
    visible_.assign(blockers_.size(), 0.0f);
    lights_.clear();
}

Pointf BattleFogOfWar::nodePosition(int x, int y) const
{
    return {x * cellSize_, y * cellSize_, 0};
}

bool BattleFogOfWar::blocked(int x, int y) const
{
    return x < 0 || y < 0 || x > cells_ || y > cells_
        || blockers_[y * textureSize() + x] != 0;
}

bool BattleFogOfWar::lineOfSight(int x0, int y0, int x1, int y1) const
{
    const int dx = std::abs(x1 - x0);
    const int dy = std::abs(y1 - y0);
    const int sx = x1 > x0 ? 1 : -1;
    const int sy = y1 > y0 ? 1 : -1;
    int ix{ }, iy{ };
    while (ix < dx || iy < dy)
    {
        const int decision = (1 + 2 * ix) * dy - (1 + 2 * iy) * dx;
        if (decision == 0)
        {
            // 視線不可從兩堵牆的交角穿過。
            if (blocked(x0 + sx, y0) || blocked(x0, y0 + sy)) return false;
            x0 += sx;
            y0 += sy;
            ++ix;
            ++iy;
        }
        else if (decision < 0)
        {
            x0 += sx;
            ++ix;
        }
        else
        {
            y0 += sy;
            ++iy;
        }
        // 遮擋物本身可見，其後方不可見。
        if (x0 == x1 && y0 == y1) return true;
        if (blocked(x0, y0)) return false;
    }
    return true;
}

void BattleFogOfWar::update(std::span<const Pointf> allies, float sightRadius,
    std::span<const BattleFogLight> lights)
{
    assert(cells_ > 0 && sightRadius > 0);
    std::fill(visible_.begin(), visible_.end(), 0.0f);
    const int radius = static_cast<int>(std::ceil(sightRadius / cellSize_));
    const float radiusSquared = sightRadius * sightRadius;
    const float inner = sightRadius * 0.65f;
    const float inverseFadeWidth = 1.0f / (sightRadius - inner);
    for (const auto& ally : allies)
    {
        const int cx = static_cast<int>(std::round(ally.x / cellSize_));
        const int cy = static_cast<int>(std::round(ally.y / cellSize_));
        for (int y = std::max(0, cy - radius); y <= std::min(cells_, cy + radius); ++y)
        {
            for (int x = std::max(0, cx - radius); x <= std::min(cells_, cx + radius); ++x)
            {
                const auto position = nodePosition(x, y);
                const float dx = position.x - ally.x, dy = position.y - ally.y;
                const float distanceSquared = dx * dx + dy * dy;
                if (distanceSquared >= radiusSquared || !lineOfSight(cx, cy, x, y)) continue;
                const auto index = y * textureSize() + x;
                const float t = std::clamp((std::sqrt(distanceSquared) - inner) * inverseFadeWidth, 0.0f, 1.0f);
                visible_[index] = std::max(visible_[index], falloff(t));
            }
        }
    }
    setLights(lights);
}

void BattleFogOfWar::setLights(std::span<const BattleFogLight> lights)
{
    lights_.clear();
    lights_.reserve(lights.size());
    for (const auto& light : lights)
    {
        assert(light.radius > 0 && light.strength >= 0 && light.actorStrength >= 0);
        lights_.push_back({light, light.radius * light.radius, 1.0f / light.radius,
            static_cast<int>(std::round(light.position.x / cellSize_)),
            static_cast<int>(std::round(light.position.y / cellSize_))});
    }
}

float BattleFogOfWar::sample(std::span<const float> values, Pointf position) const
{
    const float x = std::clamp(position.x / cellSize_, 0.0f, static_cast<float>(cells_));
    const float y = std::clamp(position.y / cellSize_, 0.0f, static_cast<float>(cells_));
    const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, cells_), y1 = std::min(y0 + 1, cells_);
    return std::lerp(std::lerp(values[y0 * textureSize() + x0], values[y0 * textureSize() + x1], x - x0),
        std::lerp(values[y1 * textureSize() + x0], values[y1 * textureSize() + x1], x - x0), y - y0);
}

float BattleFogOfWar::visibility(Pointf position) const
{
    if (position.x < 0 || position.y < 0 || position.x > extent() || position.y > extent()) return 0;
    return sample(visible_, position);
}

bool BattleFogOfWar::visible(Pointf position) const
{
    return visibility(position) >= 0.12f;
}

void BattleFogOfWar::writeTerrainShades(std::vector<Color>& shades) const
{
    // 戰場一開始便已探索；視野外仍保留可辨識的地形與建物。
    shades.resize(visible_.size());
    std::ranges::transform(visible_, shades.begin(), [](float sight) -> Color {
        return {12, 17, 26, static_cast<std::uint8_t>(std::lerp(150.0f, 60.0f, sight))};
    });
}

Color BattleFogOfWar::spriteLight(Pointf position, Color color, bool combatRevealed) const
{
    // 本體只接受穩定的環境明暗，彈道的微光另按身體局部座標取樣。
    const float ambient = std::max(combatRevealed ? 0.92f : 0.0f,
        std::lerp(0.78f, 0.90f, visibility(position)));
    color.r = static_cast<std::uint8_t>(color.r * ambient);
    color.g = static_cast<std::uint8_t>(color.g * ambient);
    color.b = static_cast<std::uint8_t>(color.b * ambient);
    return color;
}

bool BattleFogOfWar::hasLightInBounds(Pointf minimum, Pointf maximum, bool ground) const
{
    return std::ranges::any_of(lights_, [&](const PreparedLight& prepared) {
        const auto& light = prepared.light;
        if ((ground ? light.strength : light.actorStrength) == 0) return false;
        const auto p = light.position;
        const Pointf closest{std::clamp(p.x, minimum.x, maximum.x), std::clamp(p.y, minimum.y, maximum.y),
            std::clamp(p.z, minimum.z, maximum.z)};
        return lengthSquared(p - closest) < prepared.radiusSquared;
    });
}

BattleSurfaceLight BattleFogOfWar::surfaceLight(Pointf position, bool ground) const
{
    float strongest{};
    Pointf primary, total;
    for (const auto& prepared : lights_)
    {
        const auto& light = prepared.light;
        const float gain = ground ? light.strength : light.actorStrength;
        const float distanceSquared = lengthSquared(light.position - position);
        if (gain == 0 || distanceSquared >= prepared.radiusSquared) continue;
        const int cellX = static_cast<int>(std::round(position.x / cellSize_));
        const int cellY = static_cast<int>(std::round(position.y / cellSize_));
        if (!lineOfSight(prepared.cellX, prepared.cellY, cellX, cellY)) continue;
        const float strength = falloff(std::sqrt(distanceSquared) * prepared.inverseRadius) * gain;
        const Pointf irradiance{light.color.r * strength, light.color.g * strength, light.color.b * strength};
        total += irradiance;
        if (strength > strongest)
        {
            strongest = strength;
            primary = irradiance;
        }
    }
    if (strongest == 0) return {};
    // 最強光源保留主色；其餘光源合計只補二成，避免齊射時把材質洗成白色。
    auto secondary = total - primary;
    const float secondaryPeak = std::max({secondary.x, secondary.y, secondary.z, 1.0f});
    secondary *= std::min(1.0f, strongest * 255.0f / secondaryPeak);
    const auto irradiance = primary + secondary * .20f;
    const float peak = std::max({irradiance.x, irradiance.y, irradiance.z}) / 255.0f;
    const float exposure = 1 / (1 + .55f * peak);
    const auto color = [&](float gain) -> Color {
        const float scale = exposure * gain * std::min(1.0f, 220 / std::max(1.0f, peak * 255 * exposure * gain));
        return {static_cast<std::uint8_t>(irradiance.x * scale),
            static_cast<std::uint8_t>(irradiance.y * scale), static_cast<std::uint8_t>(irradiance.z * scale), 255};
    };
    return {color(ground ? 1.0f : 1.05f), color(.060f)};
}
