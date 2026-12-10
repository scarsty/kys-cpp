#ifndef KYS_SRC_BATTLE_BATTLE_PROJECTILE_REFLECTION_POLICY_H
#define KYS_SRC_BATTLE_BATTLE_PROJECTILE_REFLECTION_POLICY_H

#include "BattleAttackDelivery.h"

namespace KysChess::Battle
{

class BattleProjectileReflectionPolicy
{
public:
    bool allows(const BattleProjectileReflectionDescriptor& descriptor) const;
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_PROJECTILE_REFLECTION_POLICY_H
