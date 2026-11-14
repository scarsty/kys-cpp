#pragma once

#include "BattleFrameContext.h"
#include "BattleProjectileEvents.h"
#include "BattleStatusSystem.h"

namespace KysChess::Battle::CoreDetail
{

inline constexpr int CoreRoleStatusEffectFrames = 48;

inline constexpr int CoreBlockAndEvadeEffectFrames = 18;

void appendFramePendingDamage(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    BattleDamageRequest request,
    std::optional<BattleDamagePresentationInput> presentation = std::nullopt,
    int executeThresholdPct = 0,
    bool canTriggerDefenderBlock = false,
    BattleAttackProvenance provenance = { },
    std::optional<EffectDamageOrigin> effectOrigin = std::nullopt,
    CastWorkToken delayedCastWork = { });

void appendDamageAbsorptionSettlements(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::span<const BattleDamageAbsorptionInstance> absorptions,
    int settlementFrame);

void applyDamageAndLifecycle(
    BattleRuntimeState& state,
    BattleFrameContext& frame);

std::optional<BattleRescueTeleportDelta> applyOpeningRangedReposition(
    BattleRuntimeState& state, BattleFrameContext& frame, const EffectSourceBinding& binding);

BattleVisualEvent roleEffectEvent(int targetUnitId, int effectId, int durationFrames);

void appendStatusEventLog(
    std::vector<BattleLogEvent>& logEvents,
    int sourceUnitId,
    int targetUnitId,
    std::string text,
    BattleStatusSemanticId statusId = BattleStatusSemanticId::None,
    BattleResourceSemanticId resourceId = BattleResourceSemanticId::None,
    int amount = 0);

void reserveTrackedProjectileFollowUps(
    BattleRuntimeState& state,
    BattleProjectileFollowUpExpansion& expansion);

DamageChannel effectDamageChannel(BattleDamageKind kind);

// Damage owns materialization of typed gameplay damage commands because HP
// command conversion also builds Damage-owned presentation styling.
bool tryAppendFrameDamageTransaction(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const BattleHpDamageCommand& command);

bool tryAppendFrameDamageTransaction(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const BattleMpDamageCommand& command);

bool tryAppendFrameDamageTransaction(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const BattleAcceptedHitSideEffectCommand& command);

void appendHealEventLog(
    std::vector<BattleLogEvent>& logEvents,
    int sourceUnitId,
    int targetUnitId,
    int amount,
    std::string text,
    BattleResourceSemanticId resourceId = BattleResourceSemanticId::HitPoints);

void appendPoisonEffectLogEvents(
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ApplyStatusEffectCommand& command,
    const BattleStatusApplyEffectResult& result);

CastWorkToken reserveEffectDamageDescendantWork(
    BattleRuntimeState& state,
    const EffectExecutionInputs& context,
    const BattleAttackProvenance& provenance);

void appendEffectDamageOutput(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const BattleEffectDamageRequestOutput& output,
    const EffectExecutionInputs& context);

BattleDamageUnitState makeBattleDamageUnitStateFromRuntime(
    const BattleRuntimeUnit& unit,
    const BattleDamageRuntimeUnit* runtime);

void writeBattleDamageRuntimeUnitImpl(BattleDamageRuntimeUnit& runtime, const BattleDamageUnitState& unit);

BattleCooldownState makeBattleFrameCooldownStateImpl(const BattleRuntimeUnit& unit);

void applyStatusTickDamagePresentation(
    const BattleRuntimeState& state,
    BattleDamageKind kind,
    int targetUnitId,
    BattleDamagePresentationInput& presentation);

}    // namespace KysChess::Battle::CoreDetail
