#include "BattleCoreLogFormatting.h"

#include "../ChessBattleEffectSemantics.h"
#include "../ChessBattleTerms.h"
#include "../ChessEftIds.h"
#include "BattleCoreDamage.h"
#include "BattleLogSegments.h"
#include "BattleRuntimeUnits.h"
#include "BattleVariantUtil.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <limits>
#include <string_view>

namespace KysChess::Battle::CoreDetail
{

std::string_view effectSourceKindName(EffectSourceKind kind)
{
    switch (kind)
    {
    case EffectSourceKind::Combo: return "combo";
    case EffectSourceKind::Equipment: return "equipment";
    case EffectSourceKind::EquipmentSynergy: return "equipment_synergy";
    case EffectSourceKind::Neigong: return "neigong";
    case EffectSourceKind::Magic: return "magic";
    }
    assert(false);
    return {};
}

namespace
{

BattleResourceSemanticId resourceSemanticId(BattleResource resource)
{
    switch (resource)
    {
    case BattleResource::Shield: return BattleResourceSemanticId::Shield;
    case BattleResource::StatusShield: return BattleResourceSemanticId::StatusShield;
    case BattleResource::StaggerShield: return BattleResourceSemanticId::StaggerShield;
    case BattleResource::ActiveCooldown: return BattleResourceSemanticId::Cooldown;
    case BattleResource::ControlImmunityFrames:
        return BattleResourceSemanticId::ControlImmunity;
    case BattleResource::InvincibilityFrames:
        return BattleResourceSemanticId::Invincibility;
    case BattleResource::Hp:
    case BattleResource::Mp:
        return BattleResourceSemanticId::None;
    }
    assert(false);
    return BattleResourceSemanticId::None;
}

std::string_view resourceLabel(BattleResource resource)
{
    switch (resource)
    {
    case BattleResource::Shield: return "護盾";
    case BattleResource::StatusShield: return "狀態護盾";
    case BattleResource::StaggerShield: return "硬直護盾";
    case BattleResource::ActiveCooldown: return "冷卻";
    case BattleResource::ControlImmunityFrames: return "控場免疫";
    case BattleResource::InvincibilityFrames: return "無敵";
    case BattleResource::Hp:
    case BattleResource::Mp:
        return {};
    }
    assert(false);
    return {};
}

std::string_view attributeLabel(BattleAttribute attribute)
{
    switch (attribute)
    {
    case BattleAttribute::MaxHp: return "最大生命";
    case BattleAttribute::Attack: return "攻擊";
    case BattleAttribute::Defence: return "防禦";
    case BattleAttribute::Speed: return "速度";
    case BattleAttribute::CriticalChance: return "暴擊率";
    case BattleAttribute::CriticalDamage: return "暴擊傷害";
    case BattleAttribute::DodgeChance: return "閃避率";
    case BattleAttribute::MissChance: return "落空率";
    case BattleAttribute::BlockChance: return "格擋率";
    case BattleAttribute::DamageReduction: return "減傷";
    case BattleAttribute::SkillDamage: return "武功傷害";
    case BattleAttribute::AttackSpeed: return "攻速";
    case BattleAttribute::MpRecoveryBonus: return "回內加成";
    case BattleAttribute::StaggerResistance: return "硬直抗性";
    case BattleAttribute::ProjectileReflectChance: return BattleTerms::projectileCounterChance;
    case BattleAttribute::SkillReflectPercent: return BattleTerms::skillDamageReturnRatio;
    case BattleAttribute::CounterUltimateBlockChance: return "格擋反擊機率";
    case BattleAttribute::CriticalAfterDodge: return "閃避後暴擊率";
    case BattleAttribute::DashChance: return "突進率";
    case BattleAttribute::GuaranteedHit: return "必中";
    }
    assert(false);
    return {};
}

}    // namespace

int stackedModifierAmount(int amount, int stackCount)
{
    return static_cast<int>(std::clamp<std::int64_t>(
        static_cast<std::int64_t>(amount) * stackCount,
        std::numeric_limits<int>::min(),
        std::numeric_limits<int>::max()));
}

std::string attributeModifierText(
    BattleAttribute attribute,
    AttributeOperation operation,
    int amount)
{
    switch (operation)
    {
    case AttributeOperation::FlatAdd:
        return std::format("{}數值{:+}", attributeLabel(attribute), amount);
    case AttributeOperation::PercentAdd:
        return std::format("{}百分比{:+}%", attributeLabel(attribute), amount);
    case AttributeOperation::PercentagePointAdd:
        return std::format("{}百分點{:+}", attributeLabel(attribute), amount);
    case AttributeOperation::Override:
        return std::format("{}設為{}", attributeLabel(attribute), amount);
    case AttributeOperation::Multiply:
        return std::format("{}倍率{}%", attributeLabel(attribute), amount);
    case AttributeOperation::AtLeast:
        return std::format("{}至少{}", attributeLabel(attribute), amount);
    }
    assert(false);
    return {};
}

std::string damageModifierText(
    DamageModifierPerspective perspective,
    DamageModifierOperation operation,
    int amount)
{
    const std::string_view subject = perspective == DamageModifierPerspective::Outgoing
        ? "輸出傷害"
        : "承受傷害";
    switch (operation)
    {
    case DamageModifierOperation::FlatAdd:
        return std::format("{}{:+}", subject, amount);
    case DamageModifierOperation::PercentAdd:
        return std::format("{}百分比{:+}%", subject, amount);
    case DamageModifierOperation::Multiply:
        return std::format("{}倍率{}%", subject, amount);
    case DamageModifierOperation::IgnoreDefensePercent:
        return std::format("{}忽略防禦{:+}%", subject, amount);
    case DamageModifierOperation::CapSingleHitAtMaxHpPercent:
        return std::format("{}上限{}%最大生命", subject, amount);
    case DamageModifierOperation::CapSingleHitAtValue:
        return std::format("{}上限{}", subject, amount);
    case DamageModifierOperation::ExecuteBelowMaxHpPercent:
        return std::format("{}低於{}%最大生命時處決", subject, amount);
    }
    assert(false);
    return {};
}

namespace
{

bool damageModifierIsNegative(
    DamageModifierPerspective perspective,
    DamageModifierOperation operation,
    int amount)
{
    const bool outgoing = perspective == DamageModifierPerspective::Outgoing;
    switch (operation)
    {
    case DamageModifierOperation::FlatAdd:
    case DamageModifierOperation::PercentAdd:
    case DamageModifierOperation::IgnoreDefensePercent:
        return outgoing ? amount < 0 : amount > 0;
    case DamageModifierOperation::Multiply:
        return outgoing ? amount < 100 : amount > 100;
    case DamageModifierOperation::CapSingleHitAtMaxHpPercent:
        return outgoing;
    case DamageModifierOperation::ExecuteBelowMaxHpPercent:
        return !outgoing;
    case DamageModifierOperation::CapSingleHitAtValue:
        return outgoing;
    }
    assert(false);
    return false;
}

std::vector<BattleLogTextSegment> statusLogSegments(
    BattleStatusKind status,
    int durationFrames,
    int stackCount)
{
    if (durationFrames > 0)
    {
        return logStatusFrames(battleStatusLabel(status), durationFrames);
    }

    const auto counter = statusQuantityCounter(statusCatalogEntry(status).quantity);
    if (stackCount > 0 && !counter.empty())
    {
        return logSegments<BattleLogTextTone::SkillName>(
            battleStatusLabel(status),
            "（",
            std::pair{ BattleLogTextTone::ResourceValue, stackCount },
            std::pair{ BattleLogTextTone::ResourceValue, counter },
            "）");
    }
    return battleLogText(std::string(battleStatusLabel(status)), BattleLogTextTone::SkillName);
}

void appendMpResourceEffectLogEvents(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ChangeResourceEffectCommand& command,
    const BattleResourceEffectResult& result,
    int frame)
{
    if (command.resource != BattleResource::Mp)
    {
        return;
    }

    const auto reason = [&]
    {
        switch (command.kind)
        {
        case ResourceChangeKind::Restore: return std::string_view{ "回復內力" };
        case ResourceChangeKind::Grant: return std::string_view{ "獲得內力" };
        case ResourceChangeKind::Drain: return std::string_view{ "吸取內力" };
        case ResourceChangeKind::Transfer: return std::string_view{ "轉移內力" };
        case ResourceChangeKind::Remove:
        case ResourceChangeKind::RefreshToAtLeast:
            return std::string_view{};
        }
        assert(false);
        return std::string_view{};
    }();

    int removed{};
    for (const auto& delta : result.deltas)
    {
        if (delta.unitId == metadata.targetUnitId && delta.after < delta.before)
        {
            removed += delta.before - delta.after;
        }
    }
    if (removed > 0
        && (command.kind == ResourceChangeKind::Drain
            || command.kind == ResourceChangeKind::Transfer))
    {
        auto event = makeEffectLogEvent(state, metadata, metadata.targetUnitId, frame);
        event.amount = removed;
        event.statusId = BattleStatusSemanticId::MagicPointsDrained;
        event.resourceId = BattleResourceSemanticId::MagicPoints;
        event.segments = battleLogText(std::string(reason), BattleLogTextTone::SkillName);
        logEvents.push_back(std::move(event));
    }

    for (const auto& delta : result.deltas)
    {
        const int restored = delta.after - delta.before;
        if (restored <= 0)
        {
            continue;
        }
        auto event = makeEffectLogEvent(state, metadata, delta.unitId, frame);
        event.type = BattleLogEventType::Heal;
        event.amount = restored;
        event.resourceId = BattleResourceSemanticId::MagicPoints;
        event.segments = battleLogText(std::string(reason), BattleLogTextTone::SkillName);
        logEvents.push_back(std::move(event));
    }
}

int modifierRemainingFrames(const std::optional<std::int64_t>& expiresFrameExclusive, int frame)
{
    return expiresFrameExclusive ? static_cast<int>(*expiresFrameExclusive - frame) : 0;
}

const BattleStatusContribution& appliedStatusContribution(
    const BattleRuntimeState& state,
    int targetUnitId,
    const BattleStatusApplyResult& result)
{
    assert(result.appliedContributionSequence);
    const auto& statuses = state.units.require(targetUnitId).status.effects.statuses;
    const auto found = std::ranges::find(
        statuses,
        *result.appliedContributionSequence,
        &BattleStatusContribution::appliedSequence);
    assert(found != statuses.end());
    return *found;
}

void appendPersistentBehaviorModifierLogs(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    BattleStatusKind status,
    const BattleStatusContribution& contribution,
    const ApplyStatusEffectCommand& command,
    int frame)
{
    if (!command.behavior)
    {
        return;
    }

    for (const auto& rule : command.behavior->rules)
    {
        if (rule.event != EffectEvent::StatusPersistent)
        {
            continue;
        }
        for (const auto& action : rule.actions)
        {
            std::visit(Overloaded{
                [&](const ModifyAttributeAction& modifier)
                {
                    const auto amount = effectiveConstantEffectNumberValue(
                        modifier.amount,
                        contribution.stacks);
                    if (!amount)
                    {
                        return;
                    }
                    auto event = makeEffectLogEvent(
                        state,
                        metadata,
                        metadata.targetUnitId,
                        frame);
                    event.amount = *amount;
                    event.stackCount = contribution.stacks;
                    event.statusId = BattleStatusSemanticId::AttributeModifier;
                    event.segments = battleLogText(
                        std::format(
                            "{}：{}",
                            battleStatusLabel(status),
                            attributeModifierText(
                                modifier.attribute,
                                modifier.operation,
                                *amount)),
                        attributeModifierIsNegative(modifier.operation, *amount)
                            ? BattleLogTextTone::Negative
                            : BattleLogTextTone::Positive);
                    logEvents.push_back(std::move(event));
                },
                [&](const ModifyDamageAction& modifier)
                {
                    const auto amount = effectiveConstantEffectNumberValue(
                        modifier.amount,
                        contribution.stacks);
                    if (!amount)
                    {
                        return;
                    }
                    auto event = makeEffectLogEvent(
                        state,
                        metadata,
                        metadata.targetUnitId,
                        frame);
                    event.amount = *amount;
                    event.stackCount = contribution.stacks;
                    event.statusId = BattleStatusSemanticId::DamageModifier;
                    event.segments = battleLogText(
                        std::format(
                            "{}：{}",
                            battleStatusLabel(status),
                            damageModifierText(
                                modifier.perspective,
                                modifier.operation,
                                *amount)),
                        damageModifierIsNegative(
                            modifier.perspective,
                            modifier.operation,
                            *amount)
                            ? BattleLogTextTone::Negative
                            : BattleLogTextTone::Positive);
                    logEvents.push_back(std::move(event));
                },
                [&](const ModifyHealTransactionAction& modifier)
                {
                    const std::string description = modifier.operation == HealModifierOperation::Block
                        ? "禁止受療"
                        : std::format("受療{}%", modifier.percent);
                    auto event = makeEffectLogEvent(
                        state,
                        metadata,
                        metadata.targetUnitId,
                        frame);
                    event.statusId = BattleStatusSemanticId::HealModifier;
                    event.stackCount = contribution.stacks;
                    event.amount = modifier.operation == HealModifierOperation::Block
                        ? 0
                        : modifier.percent;
                    event.segments = battleLogText(
                        std::format(
                            "{}：{}",
                            battleStatusLabel(status),
                            description),
                        BattleLogTextTone::Negative);
                    logEvents.push_back(std::move(event));
                },
                [&](const auto&)
                {
                },
            }, action.value);
        }
    }
}

std::string formatExecuteStatus(int thresholdPct)
{
    if (thresholdPct <= 0)
    {
        return "觸發處決";
    }
    return std::format("觸發處決（斬殺線{}%）", thresholdPct);
}

}  // namespace

std::string toStatusText(const BattleDamageEvent& event)
{
    switch (event.type)
    {
    case BattleDamageEventType::BlockedByDualWield:
        return "互搏抵擋了本次傷害";
    default:
        break;
    }

    auto withValue = [&](const char* label)
    {
        return event.value > 0
            ? std::format("{}（{}）", label, event.value)
            : std::string(label);
    };
    switch (event.statusType)
    {
    case BattleDamageStatusType::Hitstun:
        return withValue("受擊硬直");
    case BattleDamageStatusType::Stun:
        return withValue("眩暈");
    case BattleDamageStatusType::Poison:
        return withValue("中毒");
    case BattleDamageStatusType::Bleed:
        return withValue("流血");
    case BattleDamageStatusType::MpBlocked:
        return withValue("封內");
    case BattleDamageStatusType::None:
        return "狀態";
    }
    assert(false);
    return "狀態";
}

std::vector<BattleLogTextSegment> formatAppliedStatusLog(const BattleDamageEvent& event)
{
    auto withValue = [&](const char* label)
    {
        return event.value > 0
            ? logSegments<BattleLogTextTone::Negative>(
                label,
                "（",
                std::pair{ BattleLogTextTone::ResourceValue, event.value },
                "）")
            : logSegments<BattleLogTextTone::Negative>(label);
    };
    switch (event.statusType)
    {
    case BattleDamageStatusType::Hitstun:
        return logStatusFrames<BattleLogTextTone::Negative>("受擊硬直", event.value);
    case BattleDamageStatusType::Stun:
        return logStatusFrames<BattleLogTextTone::Negative>("眩暈", event.value);
    case BattleDamageStatusType::Poison:
        return withValue("中毒");
    case BattleDamageStatusType::Bleed:
        return withValue("流血");
    case BattleDamageStatusType::MpBlocked:
        return logStatusFrames<BattleLogTextTone::Negative>("封內", event.value);
    case BattleDamageStatusType::None:
        return logSegments<BattleLogTextTone::Negative>("狀態");
    }
    assert(false);
    return logSegments<BattleLogTextTone::Negative>("狀態");
}

std::vector<BattleLogTextSegment> formatAppliedStatusLog(
    const BattleDamageTransactionResult& transaction,
    const BattleDamageEvent& event)
{
    if (event.statusType != BattleDamageStatusType::Bleed)
    {
        return formatAppliedStatusLog(event);
    }

    const auto bleed = BattleStatusSystem({}).snapshot(transaction.defenderStatus);
    const int currentStacks = std::max(
        event.value,
        bleed.stacks(BattleStatusKind::Bleed));
    const int maxStacks = std::max(
        currentStacks,
        bleed.targetTotalCapacity(BattleStatusKind::Bleed).value_or(event.maxValue));
    return logStatusRange<BattleLogTextTone::Negative>("流血", currentStacks, maxStacks, "層");
}

void appendFrameDamageResourceLogEvents(
    BattleFrameContext& frame,
    const BattleDamageTransactionResult& transaction)
{
    for (const auto& event : transaction.events)
    {
        switch (event.type)
        {
        case BattleDamageEventType::HpRestored:
            frame.visualEvents.push_back(CoreDetail::roleEffectEvent(
                event.targetUnitId,
                KysChess::EFT_HEAL,
                CoreDetail::CoreRoleStatusEffectFrames));
            CoreDetail::appendHealEventLog(
                frame.logEvents,
                event.sourceUnitId,
                event.targetUnitId,
                event.value,
                "命中回血");
            break;
        case BattleDamageEventType::MpRestored:
            CoreDetail::appendHealEventLog(
                frame.logEvents,
                event.sourceUnitId,
                event.targetUnitId,
                event.value,
                "回復內力",
                BattleResourceSemanticId::MagicPoints);
            break;
        case BattleDamageEventType::MpDrained:
            CoreDetail::appendStatusEventLog(
                frame.logEvents,
                event.sourceUnitId,
                event.targetUnitId,
                "吸取內力",
                BattleStatusSemanticId::MagicPointsDrained,
                BattleResourceSemanticId::MagicPoints,
                event.value);
            break;
        default:
            break;
        }
    }
}

BattleLogEvent makeDeathPreventionLog(const BattleDamageEvent& event)
{
    BattleLogEvent log;
    log.type = BattleLogEventType::Status;
    log.sourceUnitId = event.targetUnitId;
    log.targetUnitId = event.targetUnitId;
    log.amount = event.value;
    log.segments = logStatusFrames<BattleLogTextTone::Positive>("死亡庇護", event.value);
    return log;
}

BattleLogEvent makeFeignedDeathLog(const BattleDamageEvent& event)
{
    BattleLogEvent log;
    log.type = BattleLogEventType::Status;
    log.sourceUnitId = event.targetUnitId;
    log.targetUnitId = event.targetUnitId;
    log.amount = event.value;
    log.statusId = BattleStatusSemanticId::FeignedDeathStarted;
    log.segments = logStatusFrames<BattleLogTextTone::Positive>("假死復甦：假死", event.value);
    return log;
}

void appendExecuteStatusLog(
    BattleFrameContext& frame,
    int attackerUnitId,
    int defenderUnitId,
    int thresholdPct)
{
    CoreDetail::appendStatusEventLog(
        frame.logEvents,
        attackerUnitId,
        defenderUnitId,
        formatExecuteStatus(thresholdPct));
    frame.logEvents.back().statusId = BattleStatusSemanticId::ExecuteTriggered;
}

void appendStatusEventLog(
    std::vector<BattleLogEvent>& logEvents,
    int sourceUnitId,
    int targetUnitId,
    std::string text,
    BattleStatusSemanticId statusId,
    BattleResourceSemanticId resourceId,
    int amount)
{
    BattleLogEvent event;
    event.type = BattleLogEventType::Status;
    event.sourceUnitId = sourceUnitId;
    event.targetUnitId = targetUnitId;
    event.amount = amount;
    event.statusId = statusId;
    event.resourceId = resourceId;
    event.segments = battleLogText(std::move(text), BattleLogTextTone::SkillName);
    logEvents.push_back(std::move(event));
}

void appendHealEventLog(
    std::vector<BattleLogEvent>& logEvents,
    int sourceUnitId,
    int targetUnitId,
    int amount,
    std::string text,
    BattleResourceSemanticId resourceId)
{
    BattleLogEvent event;
    event.type = BattleLogEventType::Heal;
    event.sourceUnitId = sourceUnitId;
    event.targetUnitId = targetUnitId;
    event.amount = amount;
    event.resourceId = resourceId;
    event.segments = battleLogText(std::move(text), BattleLogTextTone::SkillName);
    logEvents.push_back(std::move(event));
}

void appendPoisonEffectLogEvents(
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ApplyStatusEffectCommand& command,
    const BattleStatusApplyEffectResult& result)
{
    if (command.status != BattleStatusKind::Poison)
    {
        return;
    }

    BattleLogEvent payload;
    payload.type = BattleLogEventType::Status;
    payload.sourceUnitId = metadata.binding.ownerUnitId;
    payload.targetUnitId = metadata.targetUnitId;
    const int damagePercent = poisonDamagePercent(command.behavior);
    payload.amount = damagePercent;
    const int triggerCount = command.stacks;
    payload.secondaryAmount = triggerCount;
    payload.statusId = BattleStatusSemanticId::PoisonPayload;
    payload.segments = battleLogText(
        std::format("中毒負載{}%（預定{}次）", damagePercent, triggerCount),
        BattleLogTextTone::Negative);
    logEvents.push_back(std::move(payload));

    if (!result.status.applied)
    {
        return;
    }

    BattleLogEvent applied;
    applied.type = BattleLogEventType::Status;
    applied.sourceUnitId = metadata.binding.ownerUnitId;
    applied.targetUnitId = metadata.targetUnitId;
    applied.amount = damagePercent;
    applied.statusId = BattleStatusSemanticId::Poison;
    applied.segments = battleLogText(
        std::format("中毒{}%", damagePercent),
        BattleLogTextTone::Negative);
    appendDurationFramesSuffix(
        applied.segments,
        result.status.appliedDurationFrames,
        BattleLogTextTone::Negative);
    logEvents.push_back(std::move(applied));
}

BattleLogEvent makeEffectLogEvent(
    const BattleRuntimeState& state,
    const EffectSourceBinding& binding,
    int targetUnitId,
    int frame)
{
    BattleLogEvent event;
    event.frame = frame;
    event.sourceUnitId = binding.ownerUnitId;
    event.targetUnitId = targetUnitId;
    event.semanticSourceTeam = binding.sourceTeam;
    event.semanticSourceKind = std::string(effectSourceKindName(binding.kind));
    if (const auto source = state.effectSourceNames.find({ binding.kind, binding.sourceId });
        source != state.effectSourceNames.end())
        event.semanticSourceName = source->second;
    return event;
}

BattleLogEvent makeEffectLogEvent(
    const BattleRuntimeState& state,
    const EffectCommandMetadata& metadata,
    int targetUnitId,
    int frame)
{
    return CoreDetail::makeEffectLogEvent(state, metadata.binding, targetUnitId, frame);
}

BattleStatusSemanticId statusSemanticId(BattleStatusKind status)
{
    switch (status)
    {
    case BattleStatusKind::Stun: return BattleStatusSemanticId::Stun;
    case BattleStatusKind::Poison: return BattleStatusSemanticId::Poison;
    case BattleStatusKind::Bleed: return BattleStatusSemanticId::Bleed;
    case BattleStatusKind::MpBlocked: return BattleStatusSemanticId::MpBlocked;
    case BattleStatusKind::TrueQi: return BattleStatusSemanticId::TrueQi;
    case BattleStatusKind::BattleSpirit: return BattleStatusSemanticId::BattleSpirit;
    case BattleStatusKind::ColdPoison:
    case BattleStatusKind::WitheredBone:
    case BattleStatusKind::SevenStarMark:
    case BattleStatusKind::NeutralizeForce:
    case BattleStatusKind::Blinded:
    case BattleStatusKind::NextAttackMiss:
    case BattleStatusKind::DamageBlockLayer:
    case BattleStatusKind::SingleHitCapLayer:
    case BattleStatusKind::PoisonExplosion:
    case BattleStatusKind::Shadowless:
    case BattleStatusKind::SwordGuard:
    case BattleStatusKind::NextAttackCritical:
    case BattleStatusKind::Huagong:
    case BattleStatusKind::Berserk:
        return BattleStatusSemanticId::None;
    case BattleStatusKind::Count:
        break;
    }
    assert(false);
    return BattleStatusSemanticId::None;
}

void appendEffectResourceLogEvents(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ChangeResourceEffectCommand& command,
    const BattleResourceEffectResult& result,
    int frame)
{
    if (command.resource == BattleResource::Mp)
    {
        appendMpResourceEffectLogEvents(state, logEvents, metadata, command, result, frame);
        return;
    }

    const auto semanticResource = resourceSemanticId(command.resource);
    if (semanticResource == BattleResourceSemanticId::None)
    {
        return;
    }

    for (const auto& delta : result.deltas)
    {
        if (delta.before == delta.after)
        {
            continue;
        }
        auto event = makeEffectLogEvent(state, metadata, delta.unitId, frame);
        event.amount = delta.after - delta.before;
        event.previousAmount = delta.before;
        event.newAmount = delta.after;
        event.statusId = BattleStatusSemanticId::ResourceChanged;
        event.resourceId = semanticResource;
        event.skillName = command.activationLog;
        const bool timeResource = command.resource == BattleResource::StatusShield
            || command.resource == BattleResource::StaggerShield
            || command.resource == BattleResource::ControlImmunityFrames
            || command.resource == BattleResource::InvincibilityFrames
            || command.resource == BattleResource::ActiveCooldown;
        event.segments = battleLogText(
            timeResource
                ? std::format(
                    "{}{}（{}→{}）",
                    resourceLabel(command.resource),
                    BattleTerms::formatSignedBattleSeconds(event.amount),
                    BattleTerms::formatBattleSeconds(delta.before),
                    BattleTerms::formatBattleSeconds(delta.after))
                : std::format(
                    "{}{:+}（{}→{}）",
                    resourceLabel(command.resource),
                    event.amount,
                    delta.before,
                    delta.after),
            event.amount > 0
                ? BattleLogTextTone::Positive
                : BattleLogTextTone::Negative);
        if (!command.activationLog.empty())
            event.segments.insert(event.segments.begin(),
                {command.activationLog + "：", BattleLogTextTone::SkillName});
        logEvents.push_back(std::move(event));
    }
}

void appendAttributeModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const BattleAttributeModifierInstance& modifier,
    int frame)
{
    auto event = makeEffectLogEvent(state, metadata, modifier.targetUnitId, frame);
    event.amount = stackedModifierAmount(modifier.amount, modifier.stackCount);
    event.stackCount = modifier.stackCount;
    event.statusId = BattleStatusSemanticId::AttributeModifier;
    const auto tone = modifier.negative ? BattleLogTextTone::Negative : BattleLogTextTone::Positive;
    event.segments = battleLogText(
        attributeModifierText(
            modifier.attribute,
            modifier.operation,
            event.amount),
        tone);
    appendDurationFramesSuffix(
        event.segments,
        modifierRemainingFrames(modifier.expiresFrameExclusive, frame),
        tone);
    logEvents.push_back(std::move(event));
}

void appendDamageModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const BattleDamageModifierInstance& modifier,
    int frame)
{
    auto event = makeEffectLogEvent(state, metadata, modifier.targetUnitId, frame);
    event.amount = stackedModifierAmount(modifier.amount, modifier.stackCount);
    event.stackCount = modifier.stackCount;
    event.statusId = BattleStatusSemanticId::DamageModifier;
    const auto tone = modifier.negative ? BattleLogTextTone::Negative : BattleLogTextTone::Positive;
    event.segments = battleLogText(
        damageModifierText(
            modifier.perspective,
            modifier.operation,
            event.amount),
        tone);
    appendDurationFramesSuffix(
        event.segments,
        modifierRemainingFrames(modifier.expiresFrameExclusive, frame),
        tone);
    logEvents.push_back(std::move(event));
}

void appendEffectStatusLogEvents(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logEvents,
    const EffectCommandMetadata& metadata,
    const ApplyStatusEffectCommand& command,
    const BattleStatusApplyResult& result,
    int frame)
{
    if (command.status == BattleStatusKind::Poison || !result.applied)
    {
        return;
    }

    const auto& contribution = appliedStatusContribution(state, metadata.targetUnitId, result);
    const int stackCount = statusCatalogEntry(command.status).quantity != StatusQuantityModel::None
        && statusCatalogEntry(command.status).quantity != StatusQuantityModel::Internal
        ? contribution.stacks
        : 0;
    const int durationFrames = result.appliedDurationFrames;

    auto event = makeEffectLogEvent(state, metadata, metadata.targetUnitId, frame);
    event.statusId = statusSemanticId(command.status);
    event.amount = durationFrames > 0
        ? durationFrames
        : stackCount > 0 ? stackCount : result.value;
    event.stackCount = stackCount;
    event.segments = statusLogSegments(command.status, durationFrames, stackCount);
    logEvents.push_back(std::move(event));

    appendPersistentBehaviorModifierLogs(
        state,
        logEvents,
        metadata,
        command.status,
        contribution,
        command,
        frame);
}

void appendAreaLifecycleLogs(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    std::span<const BattleAreaLifecycleEvent> events,
    int frame)
{
    for (const auto& area : events)
    {
        auto log = makeEffectLogEvent(state, area.source, area.source.ownerUnitId, frame);
        log.effectId = area.areaId.value;
        log.perspective = BattleLogPerspective::SourceOnly;
        if (area.type == BattleAreaLifecycleEventType::Removed)
        {
            log.statusId = BattleStatusSemanticId::AreaRemoved;
            std::string_view reason;
            switch (area.removalReason)
            {
            case BattleAreaRemovalReason::Explicit: reason = "移除"; break;
            case BattleAreaRemovalReason::Expired: reason = "到期"; break;
            case BattleAreaRemovalReason::SourceDied: reason = "來源陣亡"; break;
            case BattleAreaRemovalReason::Replaced: reason = "被取代"; break;
            }
            log.segments = battleLogText(std::format("區域結束（{}）", reason));
        }
        else
        {
            log.statusId = area.type == BattleAreaLifecycleEventType::Created
                ? BattleStatusSemanticId::AreaCreated : BattleStatusSemanticId::AreaRefreshed;
            log.amount = area.expiresFrameExclusive - frame;
            log.segments = logStatusFrames<BattleLogTextTone::Positive>(
                area.type == BattleAreaLifecycleEventType::Created ? "建立區域" : "刷新區域", log.amount);
        }
        logs.push_back(std::move(log));
    }
}

void appendStatusConsumptionLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    int targetUnitId,
    const BattleStatusConsumeResult& result,
    int frame,
    const StatusConsumptionLogOverride& logOverride)
{
    if (result.consumed)
        appendStatusConsumptionLog(state, logs, BattleStatusConsumptionReceipt{
            targetUnitId, result.consumedStatus, result.remainingStacks }, frame, logOverride);
}

void appendStatusConsumptionLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    const BattleStatusConsumptionReceipt& receipt,
    int frame,
    const StatusConsumptionLogOverride& logOverride)
{
    // Each poison charge decrement already logs a poison damage event; skip a duplicate consumption entry.
    if (receipt.contribution.kind == BattleStatusKind::Poison)
        return;
    const auto& status = receipt.contribution;
    BattleLogEvent log;
    if (status.origin)
        log = makeEffectLogEvent(state, status.origin->binding, receipt.targetUnitId, frame);
    else
    {
        log.frame = frame;
        log.sourceUnitId = status.sourceUnitId;
        log.targetUnitId = receipt.targetUnitId;
    }
    if (logOverride.sourceUnitId)
        log.sourceUnitId = *logOverride.sourceUnitId;
    if (logOverride.targetUnitId)
        log.targetUnitId = *logOverride.targetUnitId;
    log.statusId = BattleStatusSemanticId::StatusConsumed;
    log.amount = status.stacks;
    log.previousAmount = receipt.remainingStacks + status.stacks;
    log.newAmount = receipt.remainingStacks;
    log.segments = battleLogText(std::format("{}消耗{} {}（剩餘{}）",
        logOverride.actionPrefix, battleStatusLabel(status.kind), status.stacks,
        receipt.remainingStacks));
    logs.push_back(std::move(log));
}

void appendHitDamageModifierLog(
    const BattleRuntimeState& state,
    std::vector<BattleLogEvent>& logs,
    const EffectCommandMetadata& metadata,
    const ModifyDamageEffectCommand& modifier,
    int frame)
{
    auto log = makeEffectLogEvent(state, metadata.binding, metadata.targetUnitId, frame);
    log.statusId = BattleStatusSemanticId::DamageModifier;
    log.amount = modifier.amount;
    log.segments = battleLogText("本次命中：" + damageModifierText(
        modifier.perspective, modifier.operation, modifier.amount));
    logs.push_back(std::move(log));
}

}  // namespace KysChess::Battle::CoreDetail
