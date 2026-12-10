#ifndef KYS_SRC_BATTLE_BATTLE_RESCUE_REPOSITION_SYSTEM_H
#define KYS_SRC_BATTLE_BATTLE_RESCUE_REPOSITION_SYSTEM_H

#include "BattleHealSystem.h"
#include "BattlePresentation.h"
#include "../Point.h"

#include <optional>
#include <vector>

namespace KysChess::Battle
{

enum class BattleRescuePullMode
{
    Protect,
    Execute,
};

struct BattleRescueUnitSnapshot
{
    int id = -1;
    int team = 0;
    bool alive = true;
    bool isSummonedClone = false;
    int hp = 0;
    int maxHp = 0;
    int forcePullProtectRemaining = 0;
    int forcePullExecuteRemaining = 0;
    Point cell;
    BattleHealModifierState healModifiers;
};

struct BattleRescueCellSnapshot
{
    int x = 0;
    int y = 0;
    bool walkable = false;
    bool occupied = false;
    int occupantUnitId = -1;
    Pointf position;
};

struct BattleRescueTeleportDelta
{
    int unitId{};
    int pullerUnitId{};
    Point destinationCell;
    Pointf destinationPosition;
};

struct BattleRescueCounterDelta
{
    int unitId = -1;
    int protectRemainingDelta{};
    int executeRemainingDelta{};
};

struct BattleRescueHealDelta
{
    int targetUnitId = -1;
    int amount{};
    std::optional<BattleHealRequest> request;
};

struct BattleRescueInvincibilityDelta
{
    int targetUnitId = -1;
    int frames{};
};

struct BattleRescueBasicCounterAttackCommand
{
    int attackerUnitId{};
    int targetUnitId{};
};

struct BattleRescueRepositionInput
{
    BattleRescuePullMode mode = BattleRescuePullMode::Protect;
    int pulledUnitId = -1;
    int pullerTeam = 0;
    std::vector<BattleRescueUnitSnapshot> units;
};

struct BattleRescueRepositionResult
{
    std::optional<BattleRescueTeleportDelta> teleport;
    BattleRescueCounterDelta counterDelta;
    BattleRescueHealDelta heal;
    BattleRescueInvincibilityDelta invincibility;
    std::optional<BattleRescueBasicCounterAttackCommand> basicCounterAttack;
    std::vector<BattleLogEvent> logEvents;
    std::vector<BattleVisualEvent> visualEvents;
};

class BattleRescueRepositionSystem
{
public:
    BattleRescueRepositionSystem() = default;
    explicit BattleRescueRepositionSystem(std::vector<BattleRescueCellSnapshot> cells);

    BattleRescueRepositionResult resolve(const BattleRescueRepositionInput& input);
    BattleRescueRepositionResult resolveAdjacent(
        const BattleRescueRepositionInput& input, int pullerUnitId);

private:
    struct SearchSpace;

    struct TerrainCell
    {
        int snapshotIndex = -1;
        int component{};
    };

    void prepareTerrain();
    int cellIndex(Point cell) const;

    std::vector<BattleRescueCellSnapshot> cells_;
    std::vector<TerrainCell> terrain_;
    int minX_{};
    int minY_{};
    int width_{};
    int height_{};
    int componentCount_{};
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RESCUE_REPOSITION_SYSTEM_H
