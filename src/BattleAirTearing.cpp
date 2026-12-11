#include "BattleAirTearing.h"
#include "BattlePresentationEffects.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <ranges>

namespace
{
constexpr float AirTearingIntensity = 0.50f;
constexpr int Columns = 160;
constexpr int Rows = 90;
constexpr int TileCells = 8;
constexpr int BandCutoff = 3;
constexpr int BandSamplesPerUnit = 64;
constexpr int BandLastSample = 2 * BandCutoff * BandSamplesPerUnit;

const auto RefractionBand = [] {
    std::array<float, BandLastSample + 2> samples;
    for (int i = 0; i <= BandLastSample; ++i)
    {
        const float distance = float(i) / BandSamplesPerUnit - BandCutoff;
        samples[i] = (1.0f - 2.0f * distance) * std::exp(-2.0f * distance * distance);
    }
    samples.back() = samples[BandLastSample];
    return samples;
}();

struct RefractionRing
{
    Pointf center;
    float radius;
    float inverseWidth;
    float innerSquared;
    float outerSquared;
    float strength;
};

RefractionRing prepareRing(const BattleAirTearingRing& ring)
{
    assert(ring.width > 0.0f);
    const float outer = ring.radius + BandCutoff * ring.width;
    const float inner = std::max(0.0f, ring.radius - BandCutoff * ring.width);
    return {ring.center, ring.radius, 1.0f / ring.width, inner * inner, outer * outer, ring.strength};
}

bool hasRefraction(const BattleAirTearingRing& ring)
{
    return ring.strength != 0.0f;
}

bool intersects(const RefractionRing& ring, Pointf minimum, Pointf maximum)
{
    const float nearX = ring.center.x - std::clamp(ring.center.x, minimum.x, maximum.x);
    const float nearY = ring.center.y - std::clamp(ring.center.y, minimum.y, maximum.y);
    if (nearX * nearX + nearY * nearY > ring.outerSquared) return false;
    if (ring.innerSquared == 0) return true;
    const float farX = std::max(std::abs(ring.center.x - minimum.x), std::abs(ring.center.x - maximum.x));
    const float farY = std::max(std::abs(ring.center.y - minimum.y), std::abs(ring.center.y - maximum.y));
    return farX * farX + farY * farY >= ring.innerSquared;
}

Pointf sampleRefraction(Pointf destination, Pointf canvas, auto&& rings)
{
    Pointf displacement;
    for (const auto& ring : rings)
    {
        const float x = destination.x - ring.center.x;
        const float y = destination.y - ring.center.y;
        const float distanceSquared = x * x + y * y;
        if (distanceSquared == 0 || distanceSquared > ring.outerSquared || distanceSquared < ring.innerSquared) continue;
        const float distance = std::sqrt(distanceSquared);
        const float bandDistance = (distance - ring.radius) * ring.inverseWidth;
        const float sample = std::clamp((bandDistance + BandCutoff) * BandSamplesPerUnit, 0.0f, float(BandLastSample));
        const int i = static_cast<int>(sample);
        const float band = RefractionBand[i] + (RefractionBand[i + 1] - RefractionBand[i]) * (sample - i);
        const float amplitude = ring.strength * band / distance;
        displacement.x += x * amplitude;
        displacement.y += y * amplitude;
    }
    if (displacement.x == 0 && displacement.y == 0) return destination;
    constexpr float MaxDisplacement = 10.0f * AirTearingIntensity;
    const float magnitudeSquared = displacement.x * displacement.x + displacement.y * displacement.y;
    if (magnitudeSquared > MaxDisplacement * MaxDisplacement)
        displacement *= MaxDisplacement / std::sqrt(magnitudeSquared);
    // Pin the outer border so sampling never shifts off-scene and causes black edges or stretching.
    const float edgeDistance = std::min({destination.x, destination.y,
        canvas.x - destination.x, canvas.y - destination.y});
    displacement *= std::clamp(edgeDistance / 24.0f, 0.0f, 1.0f);
    const auto source = destination + displacement;
    return {std::clamp(source.x, 0.0f, canvas.x), std::clamp(source.y, 0.0f, canvas.y)};
}
}

void BattleAirTearing::clear()
{
    waves_.clear();
}

void BattleAirTearing::advance()
{
    for (auto& wave : waves_) ++wave.ageFrames;
    std::erase_if(waves_, [](const auto& wave) { return wave.ageFrames >= wave.durationFrames; });
}

void BattleAirTearing::addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position)
{
    using KysChess::Battle::BattleVisualEventType;
    if (event.type != BattleVisualEventType::ProjectileHit || !event.ultimateCast || event.attackForm == KysChess::Battle::BattleAttackForm::Melee) return;
    const bool strong = event.impactSceneShake > 0;

    BattleAirTearingWave incoming;
    incoming.position = position;
    incoming.position.z += BattleQiHeight;
    incoming.targetUnitId = event.targetUnitId;
    incoming.durationFrames = strong ? 24 : 18;
    incoming.maxRadius = strong ? (event.through ? 100.0f : 160.0f) : (event.through ? 72.0f : 96.0f);
    incoming.strength = (strong ? (event.through ? 10.0f : 12.0f) : (event.through ? 7.5f : 9.0f))
        * AirTearingIntensity;
    if (event.visualEffectId == KysChess::EFT_TIGER_BLADE)
    {
        incoming.maxRadius *= .60f;
        incoming.strength *= .50f;
    }

    // Consecutive nearby hits from the same volley share one ripple instead of stacking into full-screen jitter.
    for (auto& wave : waves_)
    {
        if (wave.ageFrames <= 2 && (wave.position - incoming.position).norm() <= 24.0f)
        {
            wave.durationFrames = std::max(wave.durationFrames, incoming.durationFrames);
            wave.maxRadius = std::max(wave.maxRadius, incoming.maxRadius);
            wave.strength = std::max(wave.strength, incoming.strength);
            return;
        }
    }
    constexpr size_t MaxWaves = 8;
    if (waves_.size() == MaxWaves) waves_.erase(waves_.begin());
    waves_.push_back(incoming);
}

BattleAirTearingRing BattleAirTearing::project(
    const BattleAirTearingWave& wave, Pointf center, float worldToScreenScale)
{
    assert(wave.durationFrames > 0);
    assert(worldToScreenScale > 0.0f);
    const float progress = std::clamp(float(wave.ageFrames) / wave.durationFrames, 0.0f, 1.0f);
    const float remaining = 1.0f - progress;
    const float radius = wave.maxRadius * (1.0f - remaining * remaining);
    const float onset = std::min(1.0f, wave.ageFrames / 2.0f);
    return {center, radius * worldToScreenScale, (14.0f + radius * 0.14f) * worldToScreenScale,
        wave.strength * worldToScreenScale * onset * remaining * std::sqrt(remaining)};
}

Pointf BattleAirTearing::sourceSample(
    Pointf destination, Pointf canvas, std::span<const BattleAirTearingRing> rings)
{
    assert(canvas.x > 0.0f && canvas.y > 0.0f);
    auto prepared = rings | std::views::filter(hasRefraction) | std::views::transform(prepareRing);
    return sampleRefraction(destination, canvas, prepared);
}

void BattleAirTearingMesh::reserve()
{
    constexpr int tileColumns = (Columns + TileCells - 1) / TileCells;
    constexpr int tileRows = (Rows + TileCells - 1) / TileCells;
    constexpr int vertices = (Columns + tileColumns) * (Rows + tileRows);
    destination.reserve(vertices);
    uv.reserve(vertices);
    indices.reserve(6 * Columns * Rows);
}

bool BattleAirTearingMesh::build(SDL_FPoint canvas, std::span<const BattleAirTearingRing> rings,
    std::pmr::memory_resource* frameMemory)
{
    assert(canvas.x > 0.0f && canvas.y > 0.0f);
    const Pointf bounds{canvas.x, canvas.y};
    std::pmr::vector<RefractionRing> visibleRings(frameMemory);
    visibleRings.reserve(rings.size());
    for (const auto& ring : rings | std::views::filter(hasRefraction))
    {
        const auto prepared = prepareRing(ring);
        if (intersects(prepared, {}, bounds)) visibleRings.push_back(prepared);
    }
    if (visibleRings.empty())
    {
        destination.clear();
        uv.clear();
        indices.clear();
        return false;
    }

    // Subdivide only cells intersecting the refraction band; draw remaining cells with original sample coordinates.
    const float stepX = canvas.x / Columns, stepY = canvas.y / Rows;
    const float inverseWidth = 1.0f / canvas.x, inverseHeight = 1.0f / canvas.y;
    std::pmr::vector<RefractionRing> localRings(frameMemory);
    localRings.reserve(visibleRings.size());
    std::pmr::vector<RefractionRing> rowRings(frameMemory);
    rowRings.reserve(visibleRings.size());
    int vertexCount{}, indexCount{};
    const auto appendTile = [&](int x, int y, int cellsX, int cellsY, std::span<const RefractionRing> tileRings) {
        const bool distort = !tileRings.empty();
        const int columns = distort ? cellsX : 1, rows = distort ? cellsY : 1;
        const int strideX = distort ? 1 : cellsX, strideY = distort ? 1 : cellsY;
        const int base = vertexCount;
        vertexCount += (columns + 1) * (rows + 1);
        if (vertexCount > static_cast<int>(destination.size()))
        {
            destination.resize(vertexCount);
            uv.resize(vertexCount);
        }
        for (int row = 0; row <= rows; ++row)
            for (int column = 0; column <= columns; ++column)
            {
                const int index = base + row * (columns + 1) + column;
                const Pointf point{(x + column * strideX) * stepX, (y + row * strideY) * stepY};
                const auto sample = distort ? sampleRefraction(point, bounds, tileRings) : point;
                destination[index] = {point.x, point.y};
                uv[index] = {sample.x * inverseWidth, sample.y * inverseHeight};
            }

        const int firstIndex = indexCount;
        indexCount += rows * columns * 6;
        if (indexCount > static_cast<int>(indices.size())) indices.resize(indexCount);
        auto* next = indices.data() + firstIndex;
        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < columns; ++column)
            {
                const int a = base + row * (columns + 1) + column, b = a + columns + 1;
                *next++ = a;
                *next++ = a + 1;
                *next++ = b;
                *next++ = a + 1;
                *next++ = b + 1;
                *next++ = b;
            }
    };
    for (int y = 0; y < Rows; y += TileCells)
    {
        const int cellsY = std::min(TileCells, Rows - y);
        rowRings.clear();
        for (const auto& ring : visibleRings)
            if (intersects(ring, {0, y * stepY}, {canvas.x, (y + cellsY) * stepY})) rowRings.push_back(ring);
        if (rowRings.empty())
        {
            appendTile(0, y, Columns, cellsY, {});
            continue;
        }
        int plainStart = 0;
        for (int x = 0; x < Columns; x += TileCells)
        {
            const int cellsX = std::min(TileCells, Columns - x);
            const Pointf minimum{x * stepX, y * stepY};
            const Pointf maximum{(x + cellsX) * stepX, (y + cellsY) * stepY};
            localRings.clear();
            for (const auto& ring : rowRings)
                if (intersects(ring, minimum, maximum)) localRings.push_back(ring);
            if (localRings.empty()) continue;
            // Merge contiguous unrefracted cells into one quad while keeping full sample density for affected cells.
            if (plainStart < x) appendTile(plainStart, y, x - plainStart, cellsY, {});
            appendTile(x, y, cellsX, cellsY, localRings);
            plainStart = x + cellsX;
        }
        if (plainStart < Columns) appendTile(plainStart, y, Columns - plainStart, cellsY, {});
    }
    destination.resize(vertexCount);
    uv.resize(vertexCount);
    indices.resize(indexCount);
    return true;
}
