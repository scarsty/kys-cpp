#pragma once

#include <cassert>

namespace KysChess::Battle
{

enum class BattleOperationType
{
    None = -1,
    Melee = 0,
    RangedProjectile = 1,
    Dash = 2,
};

inline bool isBattleOperation(BattleOperationType operation)
{
    return operation == BattleOperationType::Melee
        || operation == BattleOperationType::RangedProjectile
        || operation == BattleOperationType::Dash;
}

inline int battleOperationDamagePct(BattleOperationType)
{
    return 100;
}

inline int battleOperationIndex(BattleOperationType operation)
{
    assert(isBattleOperation(operation));
    return static_cast<int>(operation);
}

inline int toPresentationOperationKind(BattleOperationType operation)
{
    return static_cast<int>(operation);
}

}  // namespace KysChess::Battle
