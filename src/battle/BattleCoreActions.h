#ifndef KYS_SRC_BATTLE_BATTLE_CORE_ACTIONS_H
#define KYS_SRC_BATTLE_BATTLE_CORE_ACTIONS_H

#include "BattleFrameContext.h"
#include "BattleEffectAttackCastSystem.h"
#include "BattleEffectEventBridge.h"

namespace KysChess::Battle::CoreDetail
{

CastPlanEventData makeCastPlanEventData(
    int sourceUnitId,
    int magicId,
    bool ultimate,
    int preferredTargetUnitId,
    int mpBefore,
    int maxMp,
    int normalCastMpDelta,
    bool forceRanged,
    const EffectResourcesBeforeCastSnapshot& resourcesBeforeCast,
    const BattleCastProvenance* provenance = nullptr);

CastPlanEventData makeCastPlanEventData(
    const BattleCastInput& input,
    bool ultimate,
    const EffectResourcesBeforeCastSnapshot& resourcesBeforeCast,
    const BattleCastProvenance* provenance = nullptr);

bool applyKnockbackImpulse(
    BattleRuntimeState& state,
    const BattleKnockbackCommand& knockback);

void advanceActionFrameUnits(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    const BattleTickResult& movement);

bool tryCommitAutoUltimate(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    int unitId,
    bool consumeMp,
    bool announceAutoUltimate,
    std::pmr::memory_resource* frameMemoryResource,
    std::vector<int>& attackSoundIds,
    std::vector<BattleAttackSpawnRequest>& attackSpawns,
    std::vector<BattleGameplayEvent>& gameplayEvents,
    std::vector<BattleLogEvent>& logEvents,
    std::vector<BattleVisualEvent>& visualEvents,
    bool* submitted = nullptr);

void refreshRuntimeMovementProfiles(BattleRuntimeState& state);

BattleCastSkillState makePendingCastSkillPlan(BattleCastSkillState skill);

std::optional<BattleCastInput> tryMakeRuntimeCastInputForPendingCast(
    BattleRuntimeState& state,
    const BattlePendingCastAction& pending,
    std::pmr::memory_resource* frameMemoryResource);

const BattleCastSkillState& selectedCastSkill(const BattleCastInput& input, bool ultimate);

void cancelDeadRuntimeActions(BattleRuntimeState& state);

bool runtimeDashAttackEnabled(BattleRuntimeState& state, int ownerUnitId);

double battleRuntimeUnitAttackSpeed(const BattleRuntimeState& state, int unitId);

void applyPreparedAndPlannedAttackCommands(
    BattleRuntimeState& state,
    const BattleCastInput& castInput,
    BattleCastResult& cast,
    const BattleEffectCastPreparation& preparation,
    std::span<const EffectCommand> commands,
    BattleEffectAttackApplyState& effectAttackState);

void applyCommittedEffectAttackCommands(
    BattleRuntimeState& state,
    const BattleCastInput& castInput,
    std::span<const BattleEffectDispatchResult> committedEffects,
    std::vector<BattleAttackSpawnRequest>& attackSpawnRequests,
    BattleEffectAttackApplyState& effectAttackState);

void registerCommittedCastContext(
    BattleRuntimeState& state,
    const BattleCastStart& trackedCast,
    int originalTargetUnitId,
    EffectResourcesBeforeCastSnapshot resourcesBeforeCast,
    const BattleCastSkillState& skill,
    BattleOperationType operationType,
    std::span<BattleAttackSpawnRequest> attackSpawnRequests);

void stampDerivedChildCastAttacks(
    CastPropagationPolicy propagation,
    std::span<BattleAttackSpawnRequest> requests);

void queueNextFrameAttacks(
    BattleRuntimeState& state,
    std::vector<BattleAttackSpawnRequest>& requests);

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_ACTIONS_H
