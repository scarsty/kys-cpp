#pragma once

#include "BattleOperation.h"

#include <compare>
#include <utility>

namespace KysChess::Battle
{
// 前四個數值對應武功資料的棋戰投遞欄；實際近戰出手使用 Melee。
enum class BattleAttackForm { Ranged = 0, Fan = 1, Chain = 2, Ring = 3, Melee = 4 };

inline constexpr BattleOperationType battleSkillOperation(int area, bool forceRanged = false)
{
    switch (area)
    {
    case 0: return forceRanged ? BattleOperationType::RangedProjectile : BattleOperationType::Melee;
    case 1:
    case 2: return BattleOperationType::RangedProjectile;
    case 3: return forceRanged ? BattleOperationType::RangedProjectile : BattleOperationType::HeavyCast;
    default: return BattleOperationType::None;
    }
}

inline constexpr BattleAttackForm resolveBattleAttackForm(BattleOperationType operation, BattleAttackForm rangedForm)
{
    if (operation == BattleOperationType::Melee || operation == BattleOperationType::Dash) return BattleAttackForm::Melee;
    assert(operation == BattleOperationType::HeavyCast || operation == BattleOperationType::RangedProjectile);
    return rangedForm;
}

inline constexpr int BattleMeleeSplashRadius = 200;
inline constexpr int BattleMeleeGuardFrames = 45;
inline constexpr int BattleMeleeGuardReductionPct = 20;

struct BattleConductionConfig
{
    int bounceCount = 2;
    int bounceRange = 220;
    int damageReductionPerBouncePct = 25;

    auto operator<=>(const BattleConductionConfig&) const = default;
};

inline constexpr bool isBattleWave(BattleAttackForm style)
{
    return style == BattleAttackForm::Fan || style == BattleAttackForm::Ring;
}

inline constexpr int battleFanTravelPct(bool ultimate) { return ultimate ? 150 : 100; }
inline constexpr double battleAttackTravelSpeed(BattleAttackForm form, bool ultimate, double projectileSpeed)
{
    return form == BattleAttackForm::Ring && !ultimate ? projectileSpeed * 0.8 : projectileSpeed;
}
inline constexpr int battleTravelDecayTenths(BattleAttackForm form) { return form == BattleAttackForm::Ring ? 5 : 3; }
inline constexpr int BattleRingEdgeStrengthPct = 100 - 10 * battleTravelDecayTenths(BattleAttackForm::Ring);
inline constexpr std::pair<int, int> battleTravelStrengthRatio(BattleAttackForm form, int frame, int totalFrames)
{
    assert(totalFrames > 0 && frame >= 0);
    const int denominator = totalFrames * 10;
    const int numerator = denominator - frame * battleTravelDecayTenths(form);
    assert(numerator >= 0);
    return {numerator, denominator};
}
inline constexpr int BattleRingUltimateBonusPct = 30;
inline constexpr int BattleChainUltimateOpeningPct = 130;
inline constexpr int battleChainFalloffPct(const BattleConductionConfig& chain, bool ultimate)
{
    // 絕招各跳保留原衰減的六成，四捨五入至整數百分點。
    return ultimate ? (chain.damageReductionPerBouncePct * 3 + 2) / 5 : chain.damageReductionPerBouncePct;
}
inline constexpr int battleChainBounces(const BattleConductionConfig& chain, bool ultimate)
{
    return chain.bounceCount + (ultimate ? 1 : 0);
}
}
