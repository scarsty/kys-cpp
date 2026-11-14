#pragma once

#include "Engine.h"
#include "Point.h"
#include "Types.h"
#include "battle/BattleFacing.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <limits>
#include <span>

namespace BattleSceneRenderMath
{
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

inline constexpr int FightStyleCount = 5;
inline constexpr int HurtFlashPeriod = 3;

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

    const int phase = timer % HurtFlashPeriod;
    if (phase < 2)
    {
        return { 255, 100, 100, baseColor.a };
    }
    return baseColor;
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
    constexpr float RoleInfoMinAnchorZ = 42.0f;
    constexpr float RoleInfoMaxAnchorZ = 64.0f;
    constexpr float RoleInfoAnchorScale = 0.45f;
    constexpr float RoleInfoAnchorPadding = 8.0f;
    return std::clamp(
        std::max(0.0f, static_cast<float>(textureDy)) * RoleInfoAnchorScale + RoleInfoAnchorPadding,
        RoleInfoMinAnchorZ,
        RoleInfoMaxAnchorZ);
}

inline float paperFloatingTextAnchorZ()
{
    return 80.0f;
}

inline UiRect placeFloatingText(UiRect desired, std::span<const UiRect> occupied, UiSize canvas)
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
    desired = clampToCanvas(desired);
    UiRect best = desired;
    auto bestScore = std::numeric_limits<long long>::max();
    // 優先留在事件附近；密集時向上或向兩側排開，不隱藏任何數值。
    for (int row = 0; row < 6; ++row)
    {
        for (const int lane : {0, -1, 1})
        {
            auto candidate = clampToCanvas({desired.x + lane * std::min(desired.w + 8, 120),
                desired.y - row * (desired.h + 4), desired.w, desired.h});
            long long overlap{ };
            for (const auto& rect : occupied)
            {
                const int width = std::max(0, std::min(candidate.x + candidate.w + 2, rect.x + rect.w + 2)
                    - std::max(candidate.x - 2, rect.x - 2));
                const int height = std::max(0, std::min(candidate.y + candidate.h + 2, rect.y + rect.h + 2)
                    - std::max(candidate.y - 2, rect.y - 2));
                overlap += width * height;
            }
            const auto dx = static_cast<long long>(candidate.x - desired.x);
            const auto dy = static_cast<long long>(candidate.y - desired.y);
            const auto score = overlap * 1000000 + dx * dx + dy * dy;
            if (score < bestScore)
            {
                best = candidate;
                bestScore = score;
            }
        }
    }
    return best;
}

}    // namespace BattleSceneRenderMath
