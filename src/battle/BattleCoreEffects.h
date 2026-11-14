#pragma once

#include "BattleFrameContext.h"
#include "BattleEffectEventBridge.h"
#include "BattleStatusSystem.h"

namespace KysChess::Battle::CoreDetail
{

void applyRuntimeUnitMpDelta(BattleRuntimeState& state, BattleRuntimeUnit& unit, int mpDelta);

BattleRuntimeUnitsAdvanceResult advanceRuntimeUnits(BattleRuntimeState& state);

EffectResourcesBeforeCastSnapshot snapshotEffectResourcesBeforeCast(
    const BattleRuntimeState& state);

BattleEffectEventHeaderInput nextEffectEventHeader(
    BattleRuntimeState& state,
    int ownerUnitId,
    EffectFormulaInputs formulaInputs = { });

BattleCastProvenance plannedEffectCastProvenance(
    int sourceUnitId,
    int magicId,
    bool ultimate);

BattleEffectDispatchResult dispatchCastPlannedEffects(
    BattleRuntimeState& state,
    const BattleCastInput& input,
    bool ultimate,
    const EffectResourcesBeforeCastSnapshot& resourcesBeforeCast,
    const BattleCastProvenance& provenance);

void applyEffectAttackDirectives(
    std::span<BattleAttackSpawnRequest> requests,
    const BattleEffectAttackApplyResult& result);

BattleCastStart beginEffectRootCast(
    BattleCastLifecycle& lifecycle,
    int sourceUnitId,
    int magicId,
    bool ultimate);

void cancelEffectRootCast(
    BattleRuntimeState& state,
    const BattleCastStart& start);

void reserveEffectAttack(
    BattleCastLifecycle& lifecycle,
    const BattleCastProvenance& parent,
    BattleAttackSpawnRequest& request);

void reserveEffectRootCastAttacks(
    BattleCastLifecycle& lifecycle,
    const BattleCastStart& start,
    std::span<BattleAttackSpawnRequest> requests);

std::vector<BattleEffectDispatchResult> dispatchCastCommittedEffects(
    BattleRuntimeState& state,
    const BattlePendingCastAction& pending,
    const BattleCastResult& cast);

void reduceCommandsBeforeMovement(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

void reduceCommandsBeforeAttacks(BattleRuntimeState& state, BattleFrameContext& frame);

void appendAreaDamagePulses(BattleRuntimeState& state, BattleFrameContext& frame);

BattleLogEvent makeEffectLogEvent(
    const BattleRuntimeState& state,
    const EffectSourceBinding& binding,
    int targetUnitId,
    int frame);

void appendAreaLifecycleLogs(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    std::span<const BattleAreaLifecycleEvent> events,
    int frame);

// 消耗紀錄的視角覆寫。狀態被消耗往往是持有者自身行為的結果（例如刺目攔下出招），
// 預設紀錄歸因於效果來源；需要以實際行為者呈現時覆寫來源、承受者與動作說明。
struct StatusConsumptionLogOverride
{
    std::optional<int> sourceUnitId;
    std::optional<int> targetUnitId;
    std::string actionPrefix;
};

void appendStatusConsumptionLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    const BattleStatusConsumeResult& result,
    int frame,
    const StatusConsumptionLogOverride& logOverride = { });

void appendStatusConsumptionLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    const BattleStatusConsumptionReceipt& receipt,
    int frame,
    const StatusConsumptionLogOverride& logOverride = { });

void appendHitDamageModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    const EffectCommandMetadata& metadata,
    const ModifyDamageEffectCommand& modifier,
    int frame);

void reduceCommandsAfterAttackHits(BattleRuntimeState& state, BattleFrameContext& frame);

void reduceCommandsAfterDamageLifecycle(BattleRuntimeState& state, BattleFrameContext& frame);

void completeCastCommitBarriers(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

void reduceEffectCommandBatches(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::uint64_t reductionReceiptId = 0,
    BattleEffectCommandReduction* reductionReceipt = nullptr);

void reduceEffectCommand(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const EffectCommand& command,
    BattleEffectCommandReduction* reductionReceipt = nullptr);

void completeEffectDamageContinuation(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::uint64_t continuationId);

std::vector<BattleFrameEffectCommandBatch> dispatchFrameAdvancedEffects(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    int upcomingFrame);

void applyLateFrameMpRestores(BattleRuntimeState& state, BattleFrameContext& frame);

std::vector<BattleStatusEvent> advanceStatus(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage);

void dispatchReadyCastLifecycleEffects(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

void emitPresentationFrame(BattleRuntimeState& state, BattleFrameContext& frame);

int mpRecoveryBonusPct(BattleRuntimeState& state, int unitId);

CastPropagationPolicy derivedAttackPropagation(
    const BattleAttackProvenance& sourceAttack);

}    // namespace KysChess::Battle::CoreDetail
