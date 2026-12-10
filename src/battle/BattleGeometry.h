#ifndef KYS_SRC_BATTLE_BATTLE_GEOMETRY_H
#define KYS_SRC_BATTLE_BATTLE_GEOMETRY_H

#include "BattleTypes.h"

namespace KysChess::Battle
{

struct BattleCastGeometry;
struct BattleAttackTagConfig;
enum class BattleOperationType;
enum class BattleAttackForm;

double battleAttackReach(
    BattleAttackForm form,
    int selectDistance,
    const BattleMovementConfig& movement,
    const BattleCastGeometry& cast,
    const BattleAttackTagConfig& tags,
    double meleeAttackHitRadius);

class BattleGeometry
{
public:
    explicit BattleGeometry(BattleMovementGeometry geometry);

    const BattleMovementGeometry& source() const { return source_; }

    const BattleMovementConfig& movementConfig() const { return movementConfig_; }

private:
    BattleMovementGeometry source_;
    BattleMovementConfig movementConfig_;
};

}    // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_GEOMETRY_H
