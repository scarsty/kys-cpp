#pragma once

#include "BattleAttackDelivery.h"

namespace KysChess::Battle
{
enum class BattleAttackForm { Melee, Ranged, Fan, Ring, Chain };

inline constexpr BattleAttackForm battleAttackForm(BattleOperationType operation, BattleAttackTravelStyle style)
{
    if (operation == BattleOperationType::Melee) return BattleAttackForm::Melee;
    assert(operation == BattleOperationType::TrackingProjectile || operation == BattleOperationType::RangedProjectile);
    switch (style)
    {
    case BattleAttackTravelStyle::QiWave: return BattleAttackForm::Fan;
    case BattleAttackTravelStyle::QiBurst: return BattleAttackForm::Ring;
    case BattleAttackTravelStyle::Conduction: return BattleAttackForm::Chain;
    case BattleAttackTravelStyle::Projectile: return BattleAttackForm::Ranged;
    }
    assert(false);
    return {};
}

inline constexpr int battleFanTravelPct(bool ultimate) { return ultimate ? 150 : 100; }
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
