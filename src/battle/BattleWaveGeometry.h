#pragma once

#include "BattleAttackDelivery.h"
#include "../Point.h"

#include <cmath>
#include <numbers>

namespace KysChess::Battle
{
inline constexpr float BattleWaveFanSlope = .36f;

// 判定、貼圖網格及光源共用同一條名義波前；bodyRadius 是單位身體的接觸容差。
inline Pointf battleWaveFrontDirection(BattleAttackTravelStyle style, Pointf forward, float fraction)
{
    const float halfAngle = std::atan(BattleWaveFanSlope);
    const float angle = style == BattleAttackTravelStyle::QiBurst
        ? fraction * 2 * std::numbers::pi_v<float>
        : std::atan2(forward.y, forward.x) + (fraction * 2 - 1) * halfAngle;
    return {std::cos(angle), std::sin(angle)};
}

inline Pointf battleWaveFrontPoint(BattleAttackTravelStyle style, Pointf origin,
    Pointf forward, float radius, float fraction)
{
    const auto direction = battleWaveFrontDirection(style, forward, fraction);
    return origin + Pointf{direction.x * radius, direction.y * radius};
}

inline bool battleWaveContacts(BattleAttackTravelStyle style, Pointf origin, Pointf forward,
    float previousRadius, float radius, float bodyRadius, Pointf target)
{
    const auto relative = target - origin;
    const float distance = relative.norm();
    if (distance < previousRadius - bodyRadius || distance > radius + bodyRadius) return false;
    if (style == BattleAttackTravelStyle::QiBurst) return true;
    forward.normXYTo(1);
    const float along = relative.x * forward.x + relative.y * forward.y;
    const float across = std::abs(relative.x * forward.y - relative.y * forward.x);
    return along >= 0 && across <= along * BattleWaveFanSlope + bodyRadius;
}
}
