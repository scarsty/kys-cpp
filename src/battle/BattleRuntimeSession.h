#ifndef KYS_SRC_BATTLE_BATTLE_RUNTIME_SESSION_H
#define KYS_SRC_BATTLE_BATTLE_RUNTIME_SESSION_H

#include "BattleInitialization.h"
#include "BattleRuntimeRules.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KysChess::Battle
{

struct BattleSetupUnitInput
{
    int unitId = -1;
    int realRoleId = -1;
    std::string name;
    int headId = -1;
    int team = -1;
    int sourceOrder = 0;
    bool alive = true;
    int gridX = 0;
    int gridY = 0;
    int faceTowards = 0;
    BattleUnitVitals vitals;
    BattleUnitStats stats;
    BattleUnitMotion motion;
    BattleUnitAnimationState animation;
    int star = 1;
    int cost = 0;
    int weaponId = -1;
    int armorId = -1;
    int chessInstanceId = -1;
    int fightsWon = 0;
    int fist = 0;
    int sword = 0;
    int knife = 0;
    int unusual = 0;
    int hiddenWeapon = 0;
    bool haveAction = false;
    BattleOperationType operationType = BattleOperationType::None;
    int operationCount = 0;
    int physicalPower = 0;
    int invincible = 0;
    int frozen = 0;
    int frozenMax = 0;
    std::array<int, 5> fightFrames{ };
    std::array<int, 5> actPropertiesByMagicType{ };
    std::string skillNames;
    std::optional<BattleActionPlanSeed> actionPlan;
};

struct BattleRuntimeSessionCreationInput
{
    std::vector<BattleSetupUnitInput> units;
    BattleRuntimeSetupSeed setup;
    BattleTerrainGrid terrain;
    std::vector<BattleRescueCellSnapshot> rescueCells;
    BattleRuntimeRulesConfig rules;
    unsigned int randomSeed = 1;
    int battleFrame = 0;
};

struct BattleRuntimeSessionCreationResult;

class BattleRuntimeSession
{
public:
    explicit BattleRuntimeSession(BattleRuntimeState runtime);

    static BattleRuntimeSessionCreationResult createInitialized(BattleRuntimeSessionCreationInput input);

    // Combat advances through runFrame; surrender terminates without advancing it.
    // Callers consume both results for presentation/reporting.
    BattlePresentationFrame runFrame();
    BattlePresentationFrame runFrame(BattlePresentationFrame recycledPresentation);
    BattlePresentationFrame surrender();
    void swapSetupUnitPositions(int firstUnitId, int secondUnitId);

    const BattleRuntimeState& runtime() const;
    const BattleRuntimeUnit& requireRuntimeUnit(int unitId) const;

    auto runtimeUnits() const
    {
        return runtime_.units.cores();
    }

private:
    void endAsDefeat(BattleOutcome outcome, int frameNumber, BattlePresentationFrame& frame);
    BattleRuntimeState runtime_;
    BattleFrameRunner runner_;
    bool frameStarted_ = false;
};

struct BattleRuntimeSessionCreationResult
{
    BattleRuntimeSession session;
    BattleInitializationResult initialization;
};

}    // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RUNTIME_SESSION_H
