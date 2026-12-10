#ifndef KYS_SRC_BATTLE_BATTLE_RUNTIME_RULES_H
#define KYS_SRC_BATTLE_BATTLE_RUNTIME_RULES_H

#include "BattleLimits.h"
#include "BattleCastSystem.h"
#include "BattleCore.h"
#include "BattleHitResolver.h"
#include "BattleMovement.h"
#include "BattleMovementPhysics.h"

namespace KysChess::Battle
{

struct BattleRuntimeRulesConfig
{
    BattleGridTransform gridTransform;
    BattleMovementConfig movementConfig;
    BattleMovementPhysicsConfig movementPhysicsConfig;
    BattleMovementPhysicsCollisionWorld movementCollisionWorld;
    BattleCastConfig castConfig;
    BattleCastGeometry castGeometry;
    BattleAttackTagConfig attackTags;
    BattleFrameRescueCounterAttackConfig rescueCounterAttack;
    BattleProjectileFollowUpContext projectileFollowUps;
    BattleActionRulesConfig action;
    double rescueExecuteUnattendedRadius = 0.0;
    double meleeAttackHitRadius = 0.0;
    int maximumFrames = kBattleFrameLimit;
};

BattleRuntimeRulesConfig makeHadesBattleRuntimeRules(double tileWidth, int coordCount,
    const BattleAttackTagConfig& attackTags = {});

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RUNTIME_RULES_H
