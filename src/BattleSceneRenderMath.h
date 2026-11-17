#pragma once

#include "Engine.h"
#include "Point.h"
#include "Types.h"
#include "battle/BattleFacing.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <vector>

namespace BattleSceneRenderMath
{
struct SpriteSurfaceMesh
{
    std::vector<Pointf> local;
    std::vector<FPoint> source;
    std::vector<int> indices;
};

inline SpriteSurfaceMesh spriteSurfaceMesh(FPoint size, FPoint anchor, float cellSize)
{
    assert(size.x > 0 && size.y > 0 && cellSize > 0);
    const int columns = static_cast<int>(std::ceil(size.x / cellSize));
    const int rows = static_cast<int>(std::ceil(size.y / cellSize));
    SpriteSurfaceMesh mesh;
    mesh.local.reserve((columns + 1) * (rows + 1));
    mesh.source.reserve(mesh.local.capacity());
    mesh.indices.reserve(columns * rows * 6);
    for (int row = 0; row <= rows; ++row)
        for (int column = 0; column <= columns; ++column)
        {
            const float x = size.x * column / columns;
            const float y = size.y * row / rows;
            mesh.local.push_back({x - anchor.x, 0, anchor.y - y});
            mesh.source.push_back({x, y});
            if (column < columns && row < rows)
            {
                const int a = row * (columns + 1) + column, b = a + columns + 1;
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b + 1, b + 1, b, a});
            }
        }
    return mesh;
}

inline float projectedProjectileAngle(FPoint from, FPoint to)
{
    return std::atan2(to.y - from.y, to.x - from.x);
}

// TextureManager 會減去未縮放的索引錨點；先補償它，讓縮放及旋轉後的彈尖仍落在指定位置。
inline FPoint directionalSpriteRenderPosition(FPoint position, FPoint size, FPoint anchor,
    FPoint scale, float radians)
{
    const FPoint center{float(int(size.x * scale.x)) / 2, float(int(size.y * scale.y)) / 2};
    const FPoint local{anchor.x * scale.x - center.x, anchor.y * scale.y - center.y};
    const FPoint rotated{local.x * std::cos(radians) - local.y * std::sin(radians),
        local.x * std::sin(radians) + local.y * std::cos(radians)};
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
    // 由手部平面裁出已飛離的原尺寸圖像；柔化裁線，不擠壓彈芯與尾焰。
    const float left = anchor.x * (1 - reveal);
    const float feather = reveal < 1 ? std::min(12.0f, (anchor.x - left) * .4f) : 0;
    const std::array columns{left, left + feather, size.x};
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 2; ++row)
        {
            const int i = col * 2 + row;
            mesh.source[i] = {columns[col], row * size.y};
            const FPoint local{(columns[col] - anchor.x) * scale.x,
                (row * size.y - anchor.y) * scale.y};
            mesh.positions[i] = {position.x + local.x * std::cos(radians) - local.y * std::sin(radians),
                position.y + local.x * std::sin(radians) + local.y * std::cos(radians)};
            mesh.opacity[i] = col == 0 && reveal < 1 ? 0.0f : 1.0f;
        }
    return mesh;
}

inline constexpr int FightStyleCount = 5;
inline constexpr int HurtFlashFrames = 4;

inline float unitShakeOffset(int remainingShakeFrames, int unitId)
{
    // 抖動跟隨受擊效果自己的剩餘幀，停格與慢動作時也會同步停留。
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

    // 短暫暖色提亮保留衣服原色；不反覆把整個身體替換成紅色。
    const float amount = .22f * std::clamp(float(timer) / HurtFlashFrames, 0.0f, 1.0f);
    const auto lift = [amount](std::uint8_t channel, int highlight) {
        return static_cast<std::uint8_t>(channel + (255 - channel) * amount * highlight / 255);
    };
    return {lift(baseColor.r, 255), lift(baseColor.g, 190), lift(baseColor.b, 150), baseColor.a};
}

inline bool shouldUseWholeSceneTexture(
    bool legacyBrowser,
    int maximumTextureSize,
    int requiredWidth,
    int requiredHeight)
{
    assert(requiredWidth > 0);
    assert(requiredHeight > 0);
    return !legacyBrowser
        && (maximumTextureSize <= 0
            || (requiredWidth <= maximumTextureSize
                && requiredHeight <= maximumTextureSize));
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

inline float paperRoleInfoAnchorZ(int textureDy)
{
    // 人物網格以原尺寸直立；資訊錨點也使用待機圖頂端的完整高度。
    return std::max(0.0f, static_cast<float>(textureDy));
}

inline float paperFloatingTextAnchorZ()
{
    return 80.0f;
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
