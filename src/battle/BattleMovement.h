#ifndef KYS_SRC_BATTLE_BATTLE_MOVEMENT_H
#define KYS_SRC_BATTLE_BATTLE_MOVEMENT_H

#include "BattleGeometry.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory_resource>
#include <vector>

namespace KysChess::Battle
{

struct BattleMovementPhysicsState;

bool battleMovementTaXueUnstable(const BattleUnitState& unit);
bool battleMovementTaXueUnstable(bool taXue, const BattleMovementPhysicsState& physics);

BattleMovementTerrainLayout makeBattleMovementTerrainLayout(
    const BattleTerrainGrid& terrain,
    double tileWidth);

class BattleMovementPlanner
{
public:
    explicit BattleMovementPlanner(BattleMovementPlanInput world);

    BattleTickResult tick();
    MoveProbe probeMove(const BattleUnitState& unit,
        Pointf nextPosition,
        bool ignoreUnits,
        const std::map<int, Pointf>& reservations = { }) const;

private:
    BattleMovementPathState localPathState_;
    BattleMovementPlanInput world_;
};

}    // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_MOVEMENT_H
