#include "BattleFogOfWar.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace
{
constexpr float LightBucketSize = 144.0f;
constexpr unsigned SightCacheBits = 13;

float falloff(float t)
{
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

float lengthSquared(Pointf d)
{
    return d.x * d.x + d.y * d.y + d.z * d.z;
}

struct SurfaceLightMix
{
    void add(Color color, float strength)
    {
        const Pointf irradiance{color.r * strength, color.g * strength, color.b * strength};
        total += irradiance;
        if (strength > strongest)
        {
            strongest = strength;
            primary = irradiance;
        }
    }

    BattleSurfaceLight finish(float diffuseGain) const
    {
        if (strongest == 0) return {};
        // Keep the strongest light's hue and cap combined secondary lights at 20% so volleys do not wash textures white.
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
        return {color(diffuseGain), color(.060f)};
    }

    float strongest{};
    Pointf primary, total;
};
}

void BattleFogOfWar::reset(int cells, float cellSize, std::vector<std::uint8_t> blockers)
{
    assert(cells > 0 && cellSize > 0);
    assert(blockers.size() == static_cast<std::size_t>((cells + 1) * (cells + 1)));
    cells_ = cells;
    cellSize_ = cellSize;
    blockers_ = std::move(blockers);
    sight_cache_.assign(1u << SightCacheBits, 0);
    visible_.assign(blockers_.size(), 0.0f);
    sight_allies_.clear();
    sight_radius_ = 0;
    lights_.clear();
    light_bucket_width_ = 1 + static_cast<int>(extent() / LightBucketSize);
    light_buckets_.clear();
    light_buckets_.resize(light_bucket_width_ * light_bucket_width_);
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
    if (x0 == x1 && y0 == y1) return true;
    if (x0 < 0 || y0 < 0 || x1 < 0 || y1 < 0 || x0 > cells_ || y0 > cells_ || x1 > cells_ || y1 > cells_)
        return traceLineOfSight(x0, y0, x1, y1);

    // Map occlusion is static, so projectiles and lit meshes in the same tile share raycast results.
    // Target walls remain visible, so source-to-target ordering must be preserved.
    const auto from = std::uint64_t(y0 * textureSize() + x0);
    const auto to = std::uint64_t(y1 * textureSize() + x1);
    const auto key = 1 + from * blockers_.size() + to;
    const auto slot = key * 0x9e3779b97f4a7c15ULL >> (64 - SightCacheBits);
    auto& entry = sight_cache_[slot];
    if (entry >> 1 == key) return (entry & 1) != 0;
    const bool sight = traceLineOfSight(x0, y0, x1, y1);
    entry = (key << 1) | static_cast<std::uint64_t>(sight);
    return sight;
}

bool BattleFogOfWar::traceLineOfSight(int x0, int y0, int x1, int y1) const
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
            // Line of sight cannot squeeze through the corner where two walls meet.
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
        // The occluder itself is visible; tiles behind it are not.
        if (x0 == x1 && y0 == y1) return true;
        if (blocked(x0, y0)) return false;
    }
    return true;
}

bool BattleFogOfWar::updateVisibility(std::span<const Pointf> allies, float sightRadius, float positionTolerance)
{
    assert(cells_ > 0 && sightRadius > 0 && positionTolerance >= 0.0f);
    const float toleranceSquared = positionTolerance * positionTolerance;
    const float cellSize = cellSize_;
    if (sightRadius == sight_radius_ && std::ranges::equal(allies, sight_allies_,
        [toleranceSquared, cellSize](Pointf a, Pointf b) {
            if (toleranceSquared == 0.0f) return a.x == b.x && a.y == b.y;
            if (static_cast<int>(std::round(a.x / cellSize)) != static_cast<int>(std::round(b.x / cellSize))
                || static_cast<int>(std::round(a.y / cellSize)) != static_cast<int>(std::round(b.y / cellSize)))
            {
                return false;
            }
            const float dx = a.x - b.x, dy = a.y - b.y;
            return dx * dx + dy * dy <= toleranceSquared;
        })) return false;
    sight_radius_ = sightRadius;
    sight_allies_.assign(allies.begin(), allies.end());
    std::fill(visible_.begin(), visible_.end(), 0.0f);
    const int radius = static_cast<int>(std::ceil(sightRadius / cellSize_));
    const float radiusSquared = sightRadius * sightRadius;
    const float inner = sightRadius * 0.65f;
    const float innerSquared = inner * inner;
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
                const auto index = y * textureSize() + x;
                if (visible_[index] == 1.0f || distanceSquared >= radiusSquared) continue;
                const float sight = distanceSquared <= innerSquared ? 1.0f
                    : falloff(std::clamp((std::sqrt(distanceSquared) - inner) * inverseFadeWidth, 0.0f, 1.0f));
                if (sight > visible_[index] && lineOfSight(cx, cy, x, y)) visible_[index] = sight;
            }
        }
    }
    return true;
}

int BattleFogOfWar::lightBucketCoordinate(float position) const
{
    return std::clamp(static_cast<int>(position * (1.0f / LightBucketSize)), 0, light_bucket_width_ - 1);
}

void BattleFogOfWar::setLights(std::span<const BattleFogLight> lights)
{
    lights_.clear();
    lights_.reserve(lights.size());
    for (auto& bucket : light_buckets_) bucket.clear();
    for (const auto& light : lights)
    {
        assert(light.radius > 0 && light.strength >= 0 && light.actorStrength >= 0);
        if (light.strength == 0 && light.actorStrength == 0) continue;
        const auto index = lights_.size();
        lights_.push_back({light, light.radius * light.radius, 1.0f / light.radius,
            static_cast<int>(std::round(light.position.x / cellSize_)),
            static_cast<int>(std::round(light.position.y / cellSize_))});
        // Axis-aligned bounds are only a broad-phase filter; sampling still checks exact distance and wall occlusion.
        const int x0 = lightBucketCoordinate(light.position.x - light.radius);
        const int x1 = lightBucketCoordinate(light.position.x + light.radius);
        const int y0 = lightBucketCoordinate(light.position.y - light.radius);
        const int y1 = lightBucketCoordinate(light.position.y + light.radius);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                light_buckets_[y * light_bucket_width_ + x].push_back(index);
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
    // The battlefield starts explored; terrain and structures outside vision remain recognizable.
    shades.resize(visible_.size());
    std::ranges::transform(visible_, shades.begin(), [](float sight) -> Color {
        return {12, 17, 26, static_cast<std::uint8_t>(std::lerp(150.0f, 60.0f, sight))};
    });
}

Color BattleFogOfWar::spriteLight(Pointf position, Color color, bool combatRevealed) const
{
    // The base sprite uses steady ambient lighting; subtle projectile glow is sampled separately in local body coordinates.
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
    if (lights_.empty()) return {};
    const auto& bucket = light_buckets_[lightBucketCoordinate(position.y) * light_bucket_width_
        + lightBucketCoordinate(position.x)];
    if (bucket.empty()) return {};
    const int cellX = static_cast<int>(std::round(position.x / cellSize_));
    const int cellY = static_cast<int>(std::round(position.y / cellSize_));
    SurfaceLightMix mix;
    for (const auto index : bucket)
    {
        const auto& prepared = lights_[index];
        const auto& light = prepared.light;
        const float gain = ground ? light.strength : light.actorStrength;
        if (gain == 0) continue;
        const float distanceSquared = lengthSquared(light.position - position);
        if (distanceSquared >= prepared.radiusSquared || !lineOfSight(prepared.cellX, prepared.cellY, cellX, cellY)) continue;
        mix.add(light.color, falloff(std::sqrt(distanceSquared) * prepared.inverseRadius) * gain);
    }
    return mix.finish(ground ? 1.0f : 1.05f);
}

void BattleFogOfWar::prepareActorLightColumn(float x, float y, float minZ, float maxZ, ActorLightColumn& column) const
{
    assert(minZ <= maxZ);
    column.lights_.clear();
    const auto& bucket = light_buckets_[lightBucketCoordinate(y) * light_bucket_width_ + lightBucketCoordinate(x)];
    if (bucket.empty()) return;
    column.lights_.reserve(bucket.size());
    const int cellX = static_cast<int>(std::round(x / cellSize_));
    const int cellY = static_cast<int>(std::round(y / cellSize_));
    // Vertices in the same column vary only in height and share planar distance and wall occlusion.
    for (const auto index : bucket)
    {
        const auto& prepared = lights_[index];
        const auto& light = prepared.light;
        if (light.actorStrength == 0) continue;
        const float dx = light.position.x - x, dy = light.position.y - y;
        const float horizontalDistanceSquared = dx * dx + dy * dy;
        const float dz = light.position.z - std::clamp(light.position.z, minZ, maxZ);
        if (horizontalDistanceSquared + dz * dz >= prepared.radiusSquared ||
            !lineOfSight(prepared.cellX, prepared.cellY, cellX, cellY)) continue;
        column.lights_.push_back({light.position.z, horizontalDistanceSquared, prepared.radiusSquared,
            prepared.inverseRadius, light.actorStrength, light.color});
    }
}

BattleSurfaceLight BattleFogOfWar::ActorLightColumn::sample(float z) const
{
    SurfaceLightMix mix;
    for (const auto& light : lights_)
    {
        const float dz = light.z - z;
        const float distanceSquared = light.horizontalDistanceSquared + dz * dz;
        if (distanceSquared >= light.radiusSquared) continue;
        mix.add(light.color, falloff(std::sqrt(distanceSquared) * light.inverseRadius) * light.strength);
    }
    return mix.finish(1.05f);
}
