#ifndef KYS_SRC_BATTLE_BATTLE_WAVE_GEOMETRY_H
#define KYS_SRC_BATTLE_BATTLE_WAVE_GEOMETRY_H

#include "BattleAttackDelivery.h"
#include "../Point.h"

#include <cmath>
#include <numbers>

namespace KysChess::Battle
{
// Hit detection, textured mesh, and lighting share the same nominal wave front; bodyRadius is the unit body contact tolerance.
inline Pointf battleWaveFrontDirection(BattleAttackForm style, Pointf forward, float fraction, float fanSlope)
{
    const float angle = style == BattleAttackForm::Ring
        ? fraction * 2 * std::numbers::pi_v<float>
        : std::atan2(forward.y, forward.x) + (fraction * 2 - 1) * std::atan(fanSlope);
    return {std::cos(angle), std::sin(angle)};
}

inline Pointf battleWaveFrontPoint(BattleAttackForm style, Pointf origin,
    Pointf forward, float radius, float fraction, float fanSlope)
{
    const auto direction = battleWaveFrontDirection(style, forward, fraction, fanSlope);
    return origin + Pointf{direction.x * radius, direction.y * radius};
}

inline bool battleWaveContacts(BattleAttackForm style, Pointf origin, Pointf forward,
    float previousRadius, float radius, float bodyRadius, Pointf target, float fanSlope)
{
    const auto relative = target - origin;
    const float distance = relative.norm();
    if (distance < previousRadius - bodyRadius || distance > radius + bodyRadius) return false;
    if (style == BattleAttackForm::Ring) return true;
    forward.normXYTo(1);
    const float along = relative.x * forward.x + relative.y * forward.y;
    const float across = std::abs(relative.x * forward.y - relative.y * forward.x);
    return along >= 0 && across <= along * fanSlope + bodyRadius;
}
}

#endif // KYS_SRC_BATTLE_BATTLE_WAVE_GEOMETRY_H
