#ifndef KYS_SRC_BATTLE_BATTLE_RUNTIME_UNIT_SPAWN_H
#define KYS_SRC_BATTLE_BATTLE_RUNTIME_UNIT_SPAWN_H

#include "BattleCore.h"

#include <optional>

namespace KysChess::Battle
{

struct BattleRuntimeUnitSpawn
{
    BattleRuntimeUnit unit;
    BattleComboRuntimeFacts comboFacts;
    BattleStatusRuntimeUnit status;
    BattleDamageRuntimeUnit damage;
    BattleRescueUnitRuntime rescue;
    BattleMovementAgentState movement;
    std::optional<BattleActionPlanSeed> actionPlanSeed;

    BattleRuntimeUnitRecord makeRecord() &&;

    const BattleActionPlanSeed* actionPlan() const
    {
        return actionPlanSeed ? &*actionPlanSeed : nullptr;
    }
};

BattleStatusRuntimeUnit makeInitialStatusRuntimeUnit(
    const BattleRuntimeUnit& unit);

BattleMovementAgentState makeInitialMovementAgent(
    const BattleRuntimeUnit& unit);

void refreshRuntimeUnitSpawnDerivedState(BattleRuntimeUnitSpawn& spawn);

BattleRuntimeUnitSpawn makeRuntimeUnitSpawn(
    BattleRuntimeUnit unit,
    BattleComboRuntimeFacts comboFacts = {},
    std::optional<BattleActionPlanSeed> actionPlan = std::nullopt);

void appendRuntimeUnit(BattleRuntimeState& runtime, BattleRuntimeUnitSpawn spawn);

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RUNTIME_UNIT_SPAWN_H
