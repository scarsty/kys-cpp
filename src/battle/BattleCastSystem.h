#ifndef KYS_SRC_BATTLE_BATTLE_CAST_SYSTEM_H
#define KYS_SRC_BATTLE_BATTLE_CAST_SYSTEM_H

#include "../ChessBattleEffectTypes.h"
#include "../Point.h"
#include "BattleAttackSystem.h"
#include "BattleOperation.h"
#include "BattlePresentation.h"

#include <array>
#include <memory_resource>
#include <span>
#include <string>
#include <vector>

namespace KysChess::Battle
{

class BattleRuntimeRandom;

class BattleRuntimeUnits;

struct BattleCastUnitState
{
    int id = -1;
    Pointf position;
    Pointf facing = { 1.0f, 0.0f, 0.0f };
    bool alive = true;
    bool frozen = false;
    bool stunned = false;
    bool canStartAttack = true;
    int mp = 0;
    int maxMp = 0;
    int speed = 0;
    int attackSpeedPct = 0;
    int operationCount = 0;
    double meleeAttackReach{ };
    double dashAttackReach{ };
    bool hasEquippedSkill = false;
    bool movementDashActive = false;
    bool dashAttackEnabled = false;
    bool blinkAttackEnabled = false;
    Pointf dashVelocity;
    int dashHitCount = 1;
    bool emitDashFollowUpSkillAttack = false;
    BattleOperationType dashFollowUpOperationType = BattleOperationType::None;
};

struct BattleCastSkillState
{
    int id = -1;
    std::string name;
    int soundId = -1;
    int hurtType = 0;
    int magicType = -1;
    int visualEffectId = -1;
    int selectDistance = 1;
    int projectileSpeedMultiplierPct = 100;
    int travelPct = 100;
    int actProperty = 0;
    int magicPower = 0;
    int extraProjectileCount = 0;
    bool strengthenedMelee = false;
    double reach{ };
    double blinkReach = 0.0;
    BattleAttackForm form = BattleAttackForm::Melee;
    BattleOperationType operation() const { return id < 0 ? BattleOperationType::None : battleSkillOperation(form); }
};

int advanceOperationCountAfterCommittedCast(int operationCount,
    bool ultimate,
    BattleOperationType operationType,
    int strengthenedMeleeOperationCountThreshold);

struct BattleCastGeometry
{
    double meleeAttackEffectOffset{ };
    double projectileSpeed{ };
    double projectileSpawnOffset{ };
    double projectileBaseTravel{ };
    double projectileTravelPerSelectDistance{ };
    double dashHitPositionSpacing{ };
    double dashVelocityMagnitude{ };
    int dashHitFrameStep{ };
};

double battleProjectileTravelDistance(const BattleCastGeometry& geometry, int selectDistance);
int projectileFramesForSelectDistance(const BattleCastGeometry& geometry, int selectDistance, double speed,
    double extraTravelPixels = 0.0, int travelPct = 100);

struct BattleCastConfig
{
    std::array<int, 3> castFrames{ };
    std::array<int, 3> recoveryFrames{ };
    int castFrameJitterRadius{ };
    int minimumCooldownAfterCastPadding{ };
    int meleeBaseAttackRateMilli{ };
    int nonMeleeBaseAttackRateMilli{ };
    int attackRateMilliPerStat{ };
    int dashBaseCooldownFrames{ };
    int minimumAttackSpeedFactorPct{ };
    int maximumAttackSpeedFactorPct{ };
    int normalCastMpDelta{ };
    double minimumFacingNorm{ };
    int meleeHitTotalFrame{ };
    int strengthenedMeleeTotalFrame{ };
    double strengthenedMeleeSelectDistanceDivisor{ };
    int strengthenedMeleeStrengthPct{ };
    int dashHitTotalFrame{ };
    int strengthenedMeleeOperationCountThreshold{ };
};

int battleActionCooldownFloor(const BattleCastConfig& config, BattleOperationType operationType);
int battleActionCooldownFrames(const BattleCastConfig& config, BattleOperationType operationType,
    int effectiveSpeed, int proficiency, int attackSpeedPct = 0);
double battleEffectiveAttackSpeed(const BattleCastConfig& config, BattleOperationType operationType,
    int effectiveSpeed, int proficiency, int attackSpeedPct = 0);

struct BattleCastProjectileTarget
{
    int unitId = -1;
    Pointf position;
};

struct BattleCastInput
{
    explicit BattleCastInput(
        std::pmr::memory_resource* memoryResource = std::pmr::get_default_resource()) : projectileSpreadTargets(memoryResource)
    {
    }

    BattleCastConfig config;
    BattleCastGeometry geometry;
    BattleAttackTagConfig attackTags;
    BattleCastUnitState unit;
    BattleCastSkillState normalSkill;
    BattleCastSkillState ultimateSkill;
    int targetUnitId = -1;
    Pointf targetPosition;
    double targetDistance{ };
    std::pmr::vector<BattleCastProjectileTarget> projectileSpreadTargets;
};

enum class BattleCastBlockReason
{
    None,
    Dead,
    Frozen,
    Stunned,
    NoTarget,
    NoSkill,
    AttackNotReady,
    OutOfRange,
    MovementDashActive
};

struct BattleCastDecision
{
    bool canCast = false;
    bool ultimate = false;
    bool equipSkill = false;
    bool announceUltimate = false;
    int unitId = -1;
    int targetUnitId = -1;
    int skillId = -1;
    int soundId = -1;
    BattleOperationType operationType = BattleOperationType::None;
    BattleCastBlockReason reason = BattleCastBlockReason::None;
};

struct BattleCastAnimationTiming
{
    int castFrame = 0;
    int cooldownFrames = 0;
    int recoveryFrames = 0;
};

struct BattleCastResult
{
    BattleCastDecision decision;
    int cooldownDelta = 0;
    int mpDelta = 0;
    AttackPattern attackPattern;
    BattleCastAnimationTiming animation;
    std::vector<BattleAttackSpawnRequest> attackSpawnRequests;
    std::vector<BattleGameplayEvent> gameplayEvents;
    std::vector<BattleLogEvent> logEvents;
    Pointf actionDashVelocity;
    int actionDashFrames = 0;
    Pointf postDashRetreatVelocity;
    int postDashRetreatFrames = 0;
    std::vector<BattleVisualEvent> visualEvents;
};

BattleCastStart beginTrackedRootCastAttacks(
    BattleCastLifecycle& lifecycle,
    const BattleCastDecision& decision,
    std::span<BattleAttackSpawnRequest> attackSpawnRequests);

struct BattleBlinkCell
{
    int gridX = 0;
    int gridY = 0;
    Pointf position;
    bool walkable = true;
    bool occupied = false;
};

struct BattleBlinkGeometryInput
{
    int currentGridX = 0;
    int currentGridY = 0;
    std::vector<BattleBlinkCell> cells;
};

struct BattleBlinkTeleportDelta
{
    int unitId{ };
    int targetUnitId{ };
    bool selectedWeakest{ };
    int gridX{ };
    int gridY{ };
    Pointf position;
    Pointf facing;
};

struct BattleActionCommitInput
{
    int sourceUnitId = -1;
    Pointf committedFacing = { 1.0f, 0.0f, 0.0f };
    bool hasCast = false;
    BattleCastResult cast;
    int blinkRandomRoll = 0;
    int blinkCellRandomRoll = 0;
    CastMobilityPolicy mobility = CastMobilityPolicy::Preserve;
    bool blinkUseWeakestTarget{ };
    double blinkReach = 0.0;
    double blinkWeakTargetDefWeight = 0.0;
    BattleBlinkGeometryInput blinkGeometry;
    int strengthenedMeleeOperationCountThreshold = 0;
    BattleAttackBouncePrime projectileBouncePrime;
    std::optional<DelayedAlternateAttackBehavior> delayedAlternateAttack;
    int normalAttackActType = -1;
};

struct BattleActionCommitResult
{
    int operationCount{ };
    std::vector<BattleAttackSpawnRequest> attackSpawnRequests;
    std::vector<BattleBlinkTeleportDelta> blinkTeleports;
    bool advanceBlinkTargetMode{ };
    std::vector<BattleLogEvent> logEvents;
    std::vector<BattleVisualEvent> visualEvents;
};

class BattleCastPlanner
{
public:
    BattleCastResult plan(const BattleCastInput& input) const;
    BattleCastResult commitSelectedCast(const BattleCastInput& input, bool ultimate, BattleOperationType operationType) const;
    BattleCastResult commitSelectedCast(const BattleCastInput& input,
        const BattleCastSkillState& selectedSkill,
        bool ultimate,
        BattleOperationType operationType) const;

private:
    const BattleCastSkillState& selectSkill(const BattleCastInput& input, bool& ultimate) const;
    BattleCastBlockReason blockedReason(const BattleCastInput& input) const;
    void appendCommittedCastOutput(BattleCastResult& result,
        const BattleCastInput& input,
        const BattleCastSkillState& selectedSkill) const;
};

class BattleActionCommitSystem
{
public:
    BattleActionCommitResult commit(const BattleActionCommitInput& input,
        const BattleRuntimeUnits& units,
        BattleRuntimeRandom& random) const;
};

}    // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_CAST_SYSTEM_H
