#ifndef KYS_SRC_BATTLE_BATTLE_STRENGTHENING_H
#define KYS_SRC_BATTLE_BATTLE_STRENGTHENING_H

#include <compare>

namespace KysChess::Battle
{

struct BattleStrengthening
{
    int attackCharges{};
    int defenseCharges{};
    int damagePercent{};

    auto operator<=>(const BattleStrengthening&) const = default;
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_STRENGTHENING_H
