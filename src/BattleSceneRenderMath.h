#ifndef KYS_SRC_BATTLE_SCENE_RENDER_MATH_H
#define KYS_SRC_BATTLE_SCENE_RENDER_MATH_H

#include "BiomeKit.h"
#include "BattleWugongVfx.h"
#include "Engine.h"
#include "Point.h"
#include "TextureUpload.h"
#include "Types.h"
#include "battle/BattleFacing.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace BattleSceneRenderMath
{
inline constexpr int ClassicActorLightCellSize = 16;
inline constexpr int PaperActorLightCellSize = 8;

// Use the same frame-local bounds for billboard grounding and shadow projection.
// Kit props have a Classic pivot offset and a faint painted oval below the solid base.
inline std::optional<Rect> paperSilhouetteBounds(Rect source, std::optional<Rect> alphaBounds,
    const SpriteShadowFootprint* prop)
{
    if (prop && prop->valid) alphaBounds = prop->solidBounds;
    const Rect frame{0, 0, source.w, source.h};
    Rect crop{};
    if (!alphaBounds || !SDL_GetRectIntersection(&frame, &*alphaBounds, &crop)) return std::nullopt;
    return crop;
}

inline float groundedSilhouetteTop(float dy, float scale, const std::optional<Rect>& bounds)
{
    if (!bounds || bounds->w <= 0 || bounds->h <= 0) return dy;
    return std::min(dy, static_cast<float>(bounds->y + bounds->h) * scale);
}

inline int cyclicPropFrameIndex(int frameCount, double timeSeconds, int phaseOffset = 0)
{
    if (frameCount <= 1)
    {
        return 0;
    }
    constexpr double kPropAnimationFps = 7.5;
    const double wrapped = std::fmod(std::max(0.0, timeSeconds) * kPropAnimationFps, static_cast<double>(frameCount));
    const int base = static_cast<int>(std::floor(wrapped));
    int idx = (base + phaseOffset) % frameCount;
    if (idx < 0)
    {
        idx += frameCount;
    }
    return idx;
}

inline bool hasLightColor(Color color)
{
    return (color.r | color.g | color.b) != 0;
}

inline void collectLitTriangles(std::span<const Color> colors, std::span<const int> indices,
    std::vector<int>& litIndices)
{
    assert(indices.size() % 3 == 0);
    litIndices.resize(indices.size());
    std::size_t litIndexCount{};
    for (std::size_t i = 0; i < indices.size(); i += 3)
    {
        const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
        // Preserve interpolation between lit and shadowed areas; skip only triangles where all three vertices are unlit.
        if (hasLightColor(colors[a]) || hasLightColor(colors[b]) || hasLightColor(colors[c]))
        {
            litIndices[litIndexCount++] = a;
            litIndices[litIndexCount++] = b;
            litIndices[litIndexCount++] = c;
        }
    }
    litIndices.resize(litIndexCount);
}

constexpr void writeGridIndices(int columns, int rows, std::span<int> indices)
{
    assert(indices.size() == static_cast<std::size_t>(columns * rows * 6));
    auto* next = indices.data();
    const int stride = columns + 1;
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column)
        {
            const int a = row * stride + column, b = a + stride;
            *next++ = a;
            *next++ = a + 1;
            *next++ = b + 1;
            *next++ = b + 1;
            *next++ = b;
            *next++ = a;
        }
}

struct ConductionMesh
{
    static constexpr int Steps = 16;
    BattleVfxProjection tip;
    std::array<FPoint, (Steps + 1) * 2> destination, source;
    std::array<Color, (Steps + 1) * 2> colors;
    static constexpr auto indices = [] {
        std::array<int, Steps * 6> result{};
        writeGridIndices(1, Steps, result);
        return result;
    }();

    bool build(const BattleConductionPath& path, const BattleVfxProjector& project,
        FPoint atlasOrigin, FPoint size, float width, float alpha)
    {
        auto direction = path.to - path.from;
        direction.normXYTo(1);
        // Project the whole visible span so a bolt cannot bridge an occluded interval.
        std::array<BattleVfxProjection, Steps + 1> points;
        for (int i = 0; i <= Steps; ++i)
        {
            const auto p = project(path.at(std::lerp(path.tail, path.head, float(i) / Steps)), direction);
            if (!p) return false;
            points[i] = *p;
        }
        tip = points.back();
        auto axis = tip.anchor - points.front().anchor;
        const float length = axis.norm();
        if (length < 1) return false;
        axis.normXYTo(1);
        const Pointf normal{-axis.y, axis.x};
        for (int i = 0; i <= Steps; ++i)
        {
            const float t = float(i) / Steps;
            const float scale = std::clamp(points[i].scale, .65f, 1.6f);
            const float halfWidth = .5f * std::min(width * scale, length * .58f);
            // Unfold a complete bolt to the moving spark, then cut away its spent tail.
            const float u = std::lerp(path.tail, 1.f, t);
            const auto opacity = static_cast<uint8_t>(alpha * std::min(t * 8, 1.f));
            for (int side = 0; side < 2; ++side)
            {
                const int j = i * 2 + side;
                const auto edge = points[i].anchor + normal * (side ? halfWidth : -halfWidth);
                destination[j] = {edge.x, edge.y};
                source[j] = {atlasOrigin.x + u * size.x, atlasOrigin.y + (path.flip ? 1 - side : side) * size.y};
                colors[j] = {255, 255, 255, opacity};
            }
        }
        return true;
    }
};

struct SpriteSurfaceMesh
{
    std::vector<Pointf> local;
    std::vector<FPoint> source;
    std::vector<int> indices;
    std::size_t stride{};

    void build(FPoint size, FPoint anchor, float cellSize,
        const std::optional<Rect>& alphaBounds = std::nullopt);
};

inline void SpriteSurfaceMesh::build(FPoint size, FPoint anchor, float cellSize,
    const std::optional<Rect>& alphaBounds)
{
    assert(size.x > 0 && size.y > 0 && cellSize > 0);
    const int fullColumns = static_cast<int>(std::ceil(size.x / cellSize));
    const int fullRows = static_cast<int>(std::ceil(size.y / cellSize));
    int firstColumn = 0, firstRow = 0;
    int columns = fullColumns, rows = fullRows;
    if (alphaBounds)
    {
        const auto& [x, y, w, h] = *alphaBounds;
        if (w == 0 || h == 0)
        {
            local.clear();
            source.clear();
            indices.clear();
            stride = 0;
            return;
        }
        // Preserve original mesh sample positions plus a 1-pixel filter margin.
        firstColumn = static_cast<int>(std::max(0, x - 1) * fullColumns / size.x);
        firstRow = static_cast<int>(std::max(0, y - 1) * fullRows / size.y);
        columns = std::min(fullColumns, static_cast<int>(std::ceil((x + w + 1) * fullColumns / size.x))) - firstColumn;
        rows = std::min(fullRows, static_cast<int>(std::ceil((y + h + 1) * fullRows / size.y))) - firstRow;
    }
    const auto previousStride = stride;
    stride = columns + 1;
    const auto vertexCount = stride * (rows + 1);
    local.resize(vertexCount);
    source.resize(vertexCount);
    for (int column = 0; column <= columns; ++column)
    {
        const float x = size.x * (firstColumn + column) / fullColumns;
        local[column].x = x - anchor.x;
        source[column].x = x;
    }
    for (int row = 0; row <= rows; ++row)
    {
        const float y = size.y * (firstRow + row) / fullRows;
        for (int column = 0; column <= columns; ++column)
        {
            const auto index = row * stride + column;
            local[index] = {local[column].x, 0, anchor.y - y};
            source[index] = {source[column].x, y};
        }
    }
    const auto indexCount = std::size_t(columns) * rows * 6;
    if (previousStride != stride || indices.size() != indexCount)
    {
        indices.resize(indexCount);
        writeGridIndices(columns, rows, indices);
    }
}

inline float projectedProjectileAngle(FPoint from, FPoint to)
{
    return std::atan2(to.y - from.y, to.x - from.x);
}

// TextureManager subtracts the unscaled index anchor; pre-compensate so the scaled, rotated tip still lands at the target point.
inline FPoint directionalSpriteRenderPosition(FPoint position, FPoint size, FPoint anchor,
    FPoint scale, float radians)
{
    const FPoint center{float(int(size.x * scale.x)) / 2, float(int(size.y * scale.y)) / 2};
    const FPoint local{anchor.x * scale.x - center.x, anchor.y * scale.y - center.y};
    const float cos = std::cos(radians), sin = std::sin(radians);
    const FPoint rotated{local.x * cos - local.y * sin, local.x * sin + local.y * cos};
    return {position.x + anchor.x - center.x - rotated.x,
        position.y + anchor.y - center.y - rotated.y};
}

struct DirectionalSpriteMesh
{
    std::array<FPoint, 6> positions{};
    std::array<FPoint, 6> source{};
    std::array<float, 6> opacity{};
};

inline DirectionalSpriteMesh revealedDirectionalSprite(FPoint position, FPoint size,
    FPoint anchor, FPoint scale, float radians, float reveal)
{
    assert(reveal >= 0 && reveal <= 1);
    DirectionalSpriteMesh mesh;
    // Clip the full-size sprite from the hand plane as it leaves; feather the cut edge without squashing the core or tail.
    const float left = anchor.x * (1 - reveal);
    const float feather = reveal < 1 ? std::min(12.0f, (anchor.x - left) * .4f) : 0;
    const std::array columns{left, left + feather, size.x};
    const float cos = std::cos(radians), sin = std::sin(radians);
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 2; ++row)
        {
            const int i = col * 2 + row;
            mesh.source[i] = {columns[col], row * size.y};
            const FPoint local{(columns[col] - anchor.x) * scale.x,
                (row * size.y - anchor.y) * scale.y};
            mesh.positions[i] = {position.x + local.x * cos - local.y * sin,
                position.y + local.x * sin + local.y * cos};
            mesh.opacity[i] = col == 0 && reveal < 1 ? 0.0f : 1.0f;
        }
    return mesh;
}

inline constexpr int FightStyleCount = 5;
inline constexpr int HurtFlashFrames = 4;

inline float unitShakeOffset(int remainingShakeFrames, int unitId)
{
    // Shake tracks the hit effect's own remaining frames so it pauses in sync during hitstop and slow motion.
    uint32_t state = static_cast<uint32_t>(remainingShakeFrames)
        ^ (static_cast<uint32_t>(unitId) * 0x9e3779b9u);
    state ^= state >> 16;
    state *= 0x7feb352du;
    state ^= state >> 15;
    state *= 0x846ca68bu;
    state ^= state >> 16;
    return -2.5f + static_cast<float>(state & 0xffffu) * (5.0f / 65535.0f);
}

inline constexpr int FightStyleFallbacks[FightStyleCount][FightStyleCount - 1] = {
    { 1, 2, 3, 4 },
    { 4, 2, 3, 0 },
    { 3, 1, 4, 0 },
    { 2, 1, 4, 0 },
    { 1, 2, 3, 0 },
};

inline Pointf realTowardsFromFaceTowards(int faceTowards)
{
    return KysChess::Battle::realTowardsFromFaceTowards(faceTowards);
}

inline int firstAvailableRenderFightStyle(const std::array<int, FightStyleCount>& fightFrames)
{
    for (int style = 0; style < FightStyleCount; ++style)
    {
        if (fightFrames[style] > 0)
        {
            return style;
        }
    }
    return -1;
}

inline int resolveRenderFightStyle(const std::array<int, FightStyleCount>& fightFrames, int style)
{
    if (style >= 0 && style < FightStyleCount && fightFrames[style] > 0)
    {
        return style;
    }
    if (style >= 0 && style < FightStyleCount)
    {
        for (int fallback : FightStyleFallbacks[style])
        {
            if (fightFrames[fallback] > 0)
            {
                return fallback;
            }
        }
    }
    return firstAvailableRenderFightStyle(fightFrames);
}

inline int calRenderUnitPic(
    const std::array<int, FightStyleCount>& fightFrames,
    const Pointf& realTowards,
    int style,
    int frame)
{
    const int faceTowards = realTowardsToFaceTowards(realTowards);
    if (style < 0 || style >= FightStyleCount)
    {
        style = resolveRenderFightStyle(fightFrames, -1);
        return style >= 0 ? fightFrames[style] * faceTowards : faceTowards;
    }

    style = resolveRenderFightStyle(fightFrames, style);
    if (style < 0)
    {
        return faceTowards;
    }

    int total = 0;
    for (int i = 0; i < FightStyleCount; ++i)
    {
        if (i == style)
        {
            const int frameCount = fightFrames[style];
            const int lastFrame = frameCount - 1;
            const int clampedFrame = frame < lastFrame ? frame : lastFrame;
            return total + frameCount * faceTowards + clampedFrame;
        }
        total += fightFrames[i] * 4;
    }
    return faceTowards;
}

inline void decreaseToZero(int& value)
{
    if (value > 0)
    {
        --value;
    }
}

template <typename T>
void decreaseToZero(T& value, T step)
{
    if (value > 0)
    {
        value -= step;
    }
    if (value < 0)
    {
        value = 0;
    }
}

inline Color hurtFlashColor(int timer, const Color& baseColor)
{
    if (timer <= 0)
    {
        return baseColor;
    }

    // Brief warm highlight preserves outfit colors instead of repeatedly washing the whole body in red.
    const float amount = .22f * std::clamp(float(timer) / HurtFlashFrames, 0.0f, 1.0f);
    const auto lift = [amount](std::uint8_t channel, int highlight) {
        return static_cast<std::uint8_t>(channel + (255 - channel) * amount * highlight / 255);
    };
    return {lift(baseColor.r, 255), lift(baseColor.g, 190), lift(baseColor.b, 150), baseColor.a};
}

inline Rect classicZoomSourceRect(Rect baseWorld, Rect zoomedWorld, Rect sceneDestination, int sceneW, int sceneH)
{
    const int x = std::clamp(sceneDestination.x + (zoomedWorld.x - baseWorld.x), 0, std::max(0, sceneW - 1));
    const int y = std::clamp(sceneDestination.y + (zoomedWorld.y - baseWorld.y), 0, std::max(0, sceneH - 1));
    const int w = std::clamp(zoomedWorld.w, 1, std::max(1, sceneW - x));
    const int h = std::clamp(zoomedWorld.h, 1, std::max(1, sceneH - y));
    return {x, y, w, h};
}

struct ClassicOverlayTransform
{
    FPoint origin{};
    FPoint scale{1.0f, 1.0f};
    Rect sceneSource{};

    FPoint worldToUi(double wx, double wy) const
    {
        return {
            static_cast<float>((wx - origin.x) * scale.x),
            static_cast<float>((wy - origin.y) * scale.y),
        };
    }
};

// Classic 2D sprites draw into the scene target at 1:1, then the cropped sceneSource stretches to uiW x uiH.
inline ClassicOverlayTransform makeClassicOverlayTransform(
    Rect baseWorld, Rect sceneDestination, Rect sceneSource, int uiW, int uiH)
{
    const float sx = sceneSource.w > 0 ? float(uiW) / sceneSource.w : 1.0f;
    const float sy = sceneSource.h > 0 ? float(uiH) / sceneSource.h : 1.0f;
    return {
        {float(baseWorld.x - sceneDestination.x + sceneSource.x),
         float(baseWorld.y - sceneDestination.y + sceneSource.y)},
        {sx, sy},
        sceneSource,
    };
}

inline Pointf clampPaperCameraCenter(Pointf center, float groundWidth, float groundHeight)
{
    assert(groundWidth > 0.0f);
    assert(groundHeight > 0.0f);
    center.x = std::clamp(center.x, 0.0f, groundWidth);
    center.y = std::clamp(center.y, 0.0f, groundHeight);
    center.z = 0.0f;
    return center;
}

inline float paperRoleInfoAnchorZ(int textureDy, const std::optional<Rect>& bounds)
{
    const float top = groundedSilhouetteTop(static_cast<float>(textureDy), 1.0f, bounds);
    return std::max(0.0f, top - (bounds ? bounds->y : 0));
}

inline float paperFloatingTextAnchorZ()
{
    return 80.0f;
}

// Inverse of the renderer's isometric building sweep, for attachments on sparse supports.
inline bool inBuildingRegion(Point cell, Point center, int halfWidth, int minSum, int maxSum)
{
    const int sum = cell.x - center.x + cell.y - center.y;
    return sum >= minSum && sum <= maxSum && std::abs(cell.x - center.x - sum / 2) <= halfWidth;
}

inline bool isBiomeKitCaveRock(const KysChess::BiomeKitCellLayers& cell)
{
    return cell.foregroundPrimary.pack == KysChess::BiomeKitPack::MountainCave
        && cell.foregroundPrimary.spriteId >= KysChess::CaveKitSprite::kCaveCapBase
        && cell.foregroundPrimary.spriteId < KysChess::CaveKitSprite::kCaveCliffBase + 16;
}

inline float paperCellWallHeight(const KysChess::BiomeKitCellLayers* kitCell)
{
    if (!kitCell || kitCell->paperRail.valid())
    {
        return 0.0f;
    }
    return kitCell->paperWallHeight;
}

// Half-cell [ix-0.5, ix+0.5] x [iy-0.5, iy+0.5] diamond corners matching battleIsometricGridPosition rounding.
inline std::array<Pointf, 4> paperCaveCellCorners(int ix, int iy, int coordCount, float tileWidth)
{
    const float cx = static_cast<float>(-iy + ix + coordCount) * tileWidth;
    const float cy = static_cast<float>(iy + ix) * tileWidth;
    return {
        Pointf{ cx, cy - tileWidth, 0.0f },             // (ix - 0.5, iy - 0.5)
        Pointf{ cx + tileWidth, cy, 0.0f },             // (ix + 0.5, iy - 0.5)
        Pointf{ cx, cy + tileWidth, 0.0f },             // (ix + 0.5, iy + 0.5)
        Pointf{ cx - tileWidth, cy, 0.0f },             // (ix - 0.5, iy + 0.5)
    };
}

// Scale about the foot of the pillar, retaining the original texture and atlas UVs for lighting.
struct MountedPlacement
{
    float scale;
    Pointf offset;
};

inline MountedPlacement mountedPlacement(KysChess::CaveStyle style, int dx, int dy, Pointf right)
{
    const float factor = style == KysChess::CaveStyle::Observatory ? .61f : 1.f;
    const auto pivot = right * float(dx) - Pointf{0, 0, dy - KysChess::kClassicTileCenterOffsetPx};
    return {KysChess::kBiomeKitSpriteScale * factor, pivot * (1 - factor)};
}

inline std::array<Pointf, 4> caveFixtureQuad(Pointf anchor, Pointf right, int dx, int dy, float width, float height)
{
    const auto topLeft = anchor - right * float(dx) + Pointf{0, 0, float(dy)};
    const auto topRight = topLeft + right * width;
    const Pointf down{0, 0, -height};
    return {topLeft, topRight, topRight + down, topLeft + down};
}

inline bool wallFacesCamera(const std::array<Pointf, 4>& face, Pointf eye)
{
    const auto edge = face[1] - face[0], view = eye - face[0];
    return edge.y * view.x - edge.x * view.y > 0;
}

// A corner belongs to all four incident cells. Move it toward the lone rock
// (convex) or lone floor (concave), never across a straight or diagonal join.
struct CaveCurve
{
    static constexpr int steps = 4;
    static constexpr float maxShift = 12.f;
    std::array<FPoint, 4> shift{};
    bool side{};
    bool curved{};

    static CaveCurve cap(const KysChess::BiomeKitScenePlan& plan, int x, int y)
    {
        CaveCurve curve;
        for (int i = 0; i < 4; ++i)
        {
            const int vx = x + (i == 1 || i == 2), vy = y + (i >= 2);
            if (vx == 0 || vy == 0 || vx == plan.kGridSize || vy == plan.kGridSize) continue;
            int count = 0, sx = 0, sy = 0;
            for (int u : {-1, 1})
                for (int v : {-1, 1})
                    if (isBiomeKitCaveRock(plan.at(vx + (u - 1) / 2, vy + (v - 1) / 2)))
                    {
                        ++count;
                        sx += u;
                        sy += v;
                    }
            if (count != 1 && count != 3) continue;
            // One sixth of a cell along both grid axes, in the 36px world projection.
            const float amount = count == 1 ? maxShift * .5f : -maxShift * .5f;
            curve.shift[i] = {(sx - sy) * amount, (sx + sy) * amount};
            curve.curved = true;
        }
        return curve;
    }

    CaveCurve edge(int i) const
    {
        const auto a = shift[i], b = shift[(i + 1) % 4];
        return {{a, b, b, a}, true, a.x != 0 || a.y != 0 || b.x != 0 || b.y != 0};
    }

    Pointf offset(float u, float v) const
    {
        const auto& d = shift[v < .5f ? (u < .5f ? 0 : 1) : (u < .5f ? 3 : 2)];
        const float weight = (2 * u - 1) * (side ? 1.f : 2 * v - 1);
        return {d.x * weight * weight, d.y * weight * weight, 0};
    }
};

// Signed distance from a fighter sightline to the projected rock boundary.
// Use the same four segments as the surface mesh, including for concave caps.
inline float caveSightlineDistance(const std::array<Pointf, 4>& face, const CaveCurve& curve,
    Pointf eye, Pointf target)
{
    const auto ray = target - eye;
    const auto dot = [](Pointf a, Pointf b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    constexpr float miss = -1e6f;
    auto intersect = [&](Pointf origin, Pointf u, Pointf v, int segment) {
        const Pointf normal{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const float denom = dot(normal, ray);
        if (std::abs(denom) < .001f) return miss;
        const float t = dot(normal, origin - eye) / denom;
        if (t <= 0 || t >= 1) return miss;
        const auto hit = eye + ray * t;
        auto edgeDistance = [&](Pointf axis) {
            const float length = float(axis.norm());
            const float along = dot(hit - origin, axis) / length;
            return std::min(along, length - along);
        };
        if (segment >= 0)
        {
            // Internal subdivisions aren't exposed edges. Only feather the two
            // ends of the wall, never an extension of a middle segment.
            const float length = float(u.norm());
            const float along = dot(hit - origin, u) / length;
            if ((along < 0 && segment > 0) || (along > length && segment + 1 < CaveCurve::steps)) return miss;
            return std::min({edgeDistance(v), along + segment * length, (CaveCurve::steps - segment) * length - along});
        }
        const float d = std::min(edgeDistance(u), edgeDistance(v));
        if (!curve.curved || d < -2 * CaveCurve::maxShift) return d;
        bool inside = false;
        float nearest = 1e12f;
        for (int i = 0; i < 4; ++i)
        {
            auto a = face[i] + Pointf{curve.shift[i].x, curve.shift[i].y, 0};
            const auto edge = curve.edge(i);
            for (int j = 1; j <= CaveCurve::steps; ++j)
            {
                const float s = float(j) / CaveCurve::steps;
                const auto b = face[i] + (face[(i + 1) % 4] - face[i]) * s + edge.offset(s, 0);
                if ((a.y > hit.y) != (b.y > hit.y) && hit.x < a.x + (hit.y - a.y) * (b.x - a.x) / (b.y - a.y))
                    inside = !inside;
                const auto ab = b - a;
                const auto delta = hit - a - ab * std::clamp(dot(hit - a, ab) / dot(ab, ab), 0.f, 1.f);
                nearest = std::min(nearest, dot(delta, delta));
                a = b;
            }
        }
        return (inside ? 1.f : -1.f) * std::sqrt(nearest);
    };
    const auto u = face[1] - face[0], v = face[3] - face[0];
    if (!curve.curved || !curve.side) return intersect(face[0], u, v, -1);
    float distance = miss;
    auto a = face[0] + curve.offset(0, 0);
    for (int i = 1; i <= CaveCurve::steps; ++i)
    {
        const float s = float(i) / CaveCurve::steps;
        const auto b = face[0] + u * s + curve.offset(s, 0);
        distance = std::max(distance, intersect(a, b - a, v, i - 1));
        a = b;
    }
    return distance;
}

struct PaperWallEdgeSlice
{
    float bottomZ{};
    float topZ{};
    float sortZ{};
    float uvTopY{};
    float uvBottomY{};
};

inline Color paperWallFaceTint(const Pointf& a, const Pointf& b, const Pointf& sunDirection)
{
    // The cap corners wind counterclockwise about +Z. Edge cross +Z points out of the wall.
    const auto edge = b - a;
    const float incidence = (edge.y * sunDirection.x - edge.x * sunDirection.y) / std::hypot(edge.x, edge.y);
    const float light = 0.5f + 0.5f * incidence;
    auto channel = [light](float shade, float sun) { return static_cast<uint8_t>(std::lround(std::lerp(shade, sun, light))); };
    return { channel(178, 255), channel(191, 247), channel(214, 231), 255 };
}

constexpr PaperWallEdgeSlice computePaperWallEdgeSlice(
    float neighborHeight, float wallHeight, float textureHeight)
{
    assert(wallHeight > 0.0f);
    assert(neighborHeight >= 0.0f && neighborHeight < wallHeight);
    assert(textureHeight > 0.0f);
    const float exposedRatio = (wallHeight - neighborHeight) / wallHeight;
    return {
        .bottomZ = neighborHeight,
        .topZ = wallHeight,
        .sortZ = (neighborHeight + wallHeight) * 0.5f,
        .uvTopY = 0.0f,
        .uvBottomY = textureHeight * exposedRatio,
    };
}

inline UiRect placeFloatingText(UiRect desired, UiSize canvas)
{
    constexpr int margin = 16;
    assert(canvas.w > margin * 2 && canvas.h > margin * 2);
    desired.w = std::min(desired.w, canvas.w - margin * 2);
    desired.h = std::min(desired.h, canvas.h - margin * 2);
    const auto clampToCanvas = [&](UiRect rect) {
        rect.x = std::clamp(rect.x, margin, canvas.w - margin - rect.w);
        rect.y = std::clamp(rect.y, margin, canvas.h - margin - rect.h);
        return rect;
    };
    return clampToCanvas(desired);
}

}    // namespace BattleSceneRenderMath

#endif // KYS_SRC_BATTLE_SCENE_RENDER_MATH_H
