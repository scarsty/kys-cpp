#include "BattleFogOfWar.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace
{
float falloff(float distance, float inner, float outer)
{
    const float t = std::clamp((distance - inner) / (outer - inner), 0.0f, 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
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
    for (const auto& ally : allies)
    {
        const int cx = static_cast<int>(std::round(ally.x / cellSize_));
        const int cy = static_cast<int>(std::round(ally.y / cellSize_));
        for (int y = std::max(0, cy - radius); y <= std::min(cells_, cy + radius); ++y)
        {
            for (int x = std::max(0, cx - radius); x <= std::min(cells_, cx + radius); ++x)
            {
                const auto position = nodePosition(x, y);
                const float distance = std::hypot(position.x - ally.x, position.y - ally.y);
                if (distance >= sightRadius || !lineOfSight(cx, cy, x, y)) continue;
                const auto index = y * textureSize() + x;
                visible_[index] = std::max(visible_[index], falloff(distance, sightRadius * 0.65f, sightRadius));
            }
        }
    }
    setLights(lights);
}

void BattleFogOfWar::setLights(std::span<const BattleFogLight> lights)
{
    lights_.assign(lights.begin(), lights.end());
    for (const auto& light : lights_)
        assert(light.radius > 0 && light.strength >= 0 && light.actorStrength >= 0);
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

Color BattleFogOfWar::terrainShade(Pointf position) const
{
    const float sight = visibility(position);
    // 戰場一開始便已探索；視野外仍保留可辨識的地形與建物。
    return {12, 17, 26, static_cast<std::uint8_t>(std::lerp(150.0f, 60.0f, sight))};
}

float BattleFogOfWar::lightStrength(const BattleFogLight& light, Pointf position) const
{
    const float distance = std::hypot(light.position.x - position.x, light.position.y - position.y);
    if (distance >= light.radius) return 0;
    return lightReaches(light, position)
        ? falloff(distance, 0.0f, light.radius) * light.strength : 0.0f;
}

bool BattleFogOfWar::lightReaches(const BattleFogLight& light, Pointf position) const
{
    const int x0 = static_cast<int>(std::round(light.position.x / cellSize_));
    const int y0 = static_cast<int>(std::round(light.position.y / cellSize_));
    const int x1 = static_cast<int>(std::round(position.x / cellSize_));
    const int y1 = static_cast<int>(std::round(position.y / cellSize_));
    return lineOfSight(x0, y0, x1, y1);
}

Color BattleFogOfWar::lightGlow(Pointf position) const
{
    const float sight = visibility(position);
    if (sight == 0) return {0, 0, 0, 255};
    float r{ }, g{ }, b{ };
    for (const auto& light : lights_)
    {
        const float strength = lightStrength(light, position) * sight * 0.08f;
        r = std::max(r, light.color.r * strength);
        g = std::max(g, light.color.g * strength);
        b = std::max(b, light.color.b * strength);
    }
    // 重疊光源只取各通道的最強值，再限制曝光，避免多人交戰把地面洗白。
    const float exposure = 24.0f / std::max({24.0f, r, g, b});
    return {static_cast<std::uint8_t>(r * exposure),
        static_cast<std::uint8_t>(g * exposure),
        static_cast<std::uint8_t>(b * exposure), 255};
}

Color BattleFogOfWar::spriteLight(Pointf position, Color color, bool combatRevealed) const
{
    // 本體只接受穩定的環境明暗，彈道的微光另按身體局部座標取樣。
    const float ambient = std::max(combatRevealed ? 0.82f : 0.0f,
        1.0f - terrainShade(position).a / 255.0f);
    color.r = static_cast<std::uint8_t>(color.r * ambient);
    color.g = static_cast<std::uint8_t>(color.g * ambient);
    color.b = static_cast<std::uint8_t>(color.b * ambient);
    return color;
}

bool BattleFogOfWar::hasActorLights() const
{
    return std::ranges::any_of(lights_, [](const auto& light) { return light.actorStrength > 0; });
}

Color BattleFogOfWar::spriteGlow(Pointf position) const
{
    float strongest{};
    Color tint{};
    for (const auto& light : lights_)
    {
        if (light.actorStrength == 0) continue;
        const float distance = (light.position - position).norm();
        if (distance >= BattleActorLightRadius || !lightReaches(light, position)) continue;
        const float strength = falloff(distance, 0, BattleActorLightRadius) * light.actorStrength;
        if (strength > strongest)
        {
            strongest = strength;
            tint = light.color;
        }
    }
    // 半徑按身體尺度計算，與地面光圈分開；只取單一最強光源，不讓交戰人數洗白角色。
    constexpr float PeakBrightness = 24.0f;
    const float intensity = std::min(1.0f, strongest) * PeakBrightness / 255.0f;
    return {static_cast<std::uint8_t>(tint.r * intensity),
        static_cast<std::uint8_t>(tint.g * intensity),
        static_cast<std::uint8_t>(tint.b * intensity), 255};
}
