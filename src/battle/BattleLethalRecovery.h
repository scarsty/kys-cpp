#ifndef KYS_SRC_BATTLE_BATTLE_LETHAL_RECOVERY_H
#define KYS_SRC_BATTLE_BATTLE_LETHAL_RECOVERY_H

namespace KysChess::Battle
{
struct BattleLethalRecovery
{
    int chancePercent{};
    int survivalHp{};
    int invincibleFrames{};
    bool used = false;
    auto operator<=>(const BattleLethalRecovery&) const = default;
};
}

#endif // KYS_SRC_BATTLE_BATTLE_LETHAL_RECOVERY_H
