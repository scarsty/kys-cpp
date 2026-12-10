#ifndef KYS_SRC_BATTLE_BATTLE_CORE_DAMAGE_H
#define KYS_SRC_BATTLE_BATTLE_CORE_DAMAGE_H

#include "BattleCoreLogFormatting.h"
#include "BattleCoreRescue.h"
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

BattleHealModifierState statusHealModifiers(const BattleRuntimeUnitRecord& record, BattleHealKind kind);

BattleVisualEvent roleEffectEvent(int targetUnitId, int effectId, int durationFrames);

void reserveTrackedProjectileFollowUps(
    BattleRuntimeState& state,
    BattleProjectileFollowUpExpansion& expansion);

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

void applyStatusTickDamagePresentation(
    const BattleRuntimeState& state,
    BattleDamageKind kind,
    int targetUnitId,
    BattleDamagePresentationInput& presentation);

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_DAMAGE_H
