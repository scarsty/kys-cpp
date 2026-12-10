#ifndef KYS_SRC_BATTLE_BATTLE_CORE_LOG_FORMATTING_H
#define KYS_SRC_BATTLE_BATTLE_CORE_LOG_FORMATTING_H

#include "BattleAreaEffectSystem.h"
#include "BattleDamageSystem.h"
#include "BattleEffectCommandSystem.h"
#include "BattleFrameContext.h"
#include "BattleStatusSystem.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace KysChess::Battle::CoreDetail
{

// Perspective override for consumption logs. Status consumption often results from the holder's own action
// (e.g., Blind blocking a cast); logs default to the effect source, so override source, target, and action text to attribute the actor.
struct StatusConsumptionLogOverride
{
    std::optional<int> sourceUnitId;
    std::optional<int> targetUnitId;
    std::string actionPrefix;
};

std::string toStatusText(const BattleDamageEvent& event);

std::vector<BattleLogTextSegment> formatAppliedStatusLog(const BattleDamageEvent& event);

std::vector<BattleLogTextSegment> formatAppliedStatusLog(
    const BattleDamageTransactionResult& transaction,
    const BattleDamageEvent& event);

void appendFrameDamageResourceLogEvents(
    BattleFrameContext& frame,
    const BattleDamageTransactionResult& transaction);

BattleLogEvent makeDeathPreventionLog(const BattleDamageEvent& event);

BattleLogEvent makeFeignedDeathLog(const BattleDamageEvent& event);

void appendExecuteStatusLog(
    BattleFrameContext& frame,
    int attackerUnitId,
    int defenderUnitId,
    int thresholdPct);

void appendStatusEventLog(
    std::vector<BattleLogEvent>& logEvents,
    int sourceUnitId,
    int targetUnitId,
    std::string text,
    BattleStatusSemanticId statusId = BattleStatusSemanticId::None,
    BattleResourceSemanticId resourceId = BattleResourceSemanticId::None,
    int amount = 0);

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

BattleLogEvent makeEffectLogEvent(
    const BattleRuntimeState& state,
    const EffectSourceBinding& binding,
    int targetUnitId,
    int frame);

BattleLogEvent makeEffectLogEvent(
    const BattleRuntimeState& state,
    const EffectCommandMetadata& metadata,
    int targetUnitId,
    int frame);

BattleStatusSemanticId statusSemanticId(BattleStatusKind status);

std::string_view effectSourceKindName(EffectSourceKind kind);

int stackedModifierAmount(int amount, int stackCount);

std::string attributeModifierText(
    BattleAttribute attribute,
    AttributeOperation operation,
    int amount);

std::string damageModifierText(
    DamageModifierPerspective perspective,
    DamageModifierOperation operation,
    int amount);

void appendEffectResourceLogEvents(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ChangeResourceEffectCommand& command,
    const BattleResourceEffectResult& result,
    int frame);

void appendAttributeModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const BattleAttributeModifierInstance& modifier,
    int frame);

void appendDamageModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const BattleDamageModifierInstance& modifier,
    int frame);

void appendEffectStatusLogEvents(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ApplyStatusEffectCommand& command,
    const BattleStatusApplyResult& result,
    int frame);

void appendAreaLifecycleLogs(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    std::span<const BattleAreaLifecycleEvent> events,
    int frame);

void appendStatusConsumptionLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    int targetUnitId,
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

}    // namespace KysChess::Battle::CoreDetail

#endif // KYS_SRC_BATTLE_BATTLE_CORE_LOG_FORMATTING_H
