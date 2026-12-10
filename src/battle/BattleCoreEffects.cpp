#include "BattleCoreEffects.h"
#include "BattleCoreActions.h"
#include "BattleCoreDamage.h"
#include "BattleCoreLogFormatting.h"
#include "../ChessBattleEffectSemantics.h"
#include "../ChessBattleTerms.h"
#include "../ChessEftIds.h"
#include "BattleAreaEffectSystem.h"
#include "BattleEffectAttackCastSystem.h"
#include "BattleEffectEventBridge.h"
#include "BattleFrameContext.h"
#include "BattleLogSegments.h"
#include "BattleMath.h"
#include "BattlePresentationVisuals.h"
#include "BattleProjectileEvents.h"
#include "BattleResourceRules.h"
#include "BattleRuntimeEffects.h"
#include "BattleStatusSystem.h"
#include "BattleVariantUtil.h"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <map>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>



namespace KysChess::Battle
{

namespace
{

bool isMpBlocked(BattleRuntimeState& state, int unitId)
{
    return state.units.require(unitId).mpBlocked();
}

struct BattleCommandSinks
{
    std::vector<BattleAttackSpawnRequest>& attackSpawns;
    std::vector<BattlePendingDamageIntent>& pendingDamage;
    std::vector<BattleGameplayEvent>& gameplayEvents;
    std::vector<BattleLogEvent>& logEvents;
    std::vector<BattleVisualEvent>& visualEvents;
};

int adjustedRuntimeMpRestore(BattleRuntimeState& state, int unitId, int amount)
{
    return adjustedMpRestore(
        isMpBlocked(state, unitId),
        CoreDetail::mpRecoveryBonusPct(state, unitId),
        amount);
}

BattleVisualEvent semanticCueEvent(const BattleSemanticCueRequest& cue)
{
    BattleVisualEvent event;
    event.type = BattleVisualEventType::RoleEffect;
    event.roleEffectType = BattleRoleEffectType::StatusCue;
    event.targetUnitId = cue.targetUnitId;
    event.durationFrames = 15;
    switch (cue.family)
    {
    case BattleSemanticCueFamily::SwordIntent:
        event.effectId = EFT_CUE_SWORD;
        event.color = {160, 225, 255, 255};
        event.durationFrames = 12;
        break;
    case BattleSemanticCueFamily::Positive:
        event.effectId = EFT_CUE_POSITIVE;
        event.color = { 255, 204, 96, 220 };
        break;
    case BattleSemanticCueFamily::Protection:
        event.effectId = EFT_CUE_POSITIVE;
        event.color = { 112, 224, 255, 210 };
        break;
    case BattleSemanticCueFamily::Poison:
    case BattleSemanticCueFamily::Bleed:
    case BattleSemanticCueFamily::Control:
    case BattleSemanticCueFamily::Curse:
        assert(false && "負面狀態提示必須在排入佇列前被抑制");
        std::unreachable();
    case BattleSemanticCueFamily::Cleanse:
        event.effectId = EFT_CUE_CLEANSE;
        event.color = { 184, 255, 246, 205 };
        break;
    }
    return event;
}

bool applyFrameMpRestore(
    BattleRuntimeState& state,
    int unitId,
    int amount,
    const std::string& reason,
    std::vector<BattleLogEvent>& logEvents)
{
    auto& unit = state.units.requireCore(unitId);

    const int restored = std::min(amount, std::max(0, unit.vitals.maxMp - unit.vitals.mp));
    if (restored <= 0)
    {
        return true;
    }

    unit.vitals.mp += restored;
    CoreDetail::appendStatusEventLog(logEvents, unitId, unitId, reason);
    return true;
}

BattleCommandSinks currentFrameSinks(BattleFrameContext& frame)
{
    return {
        frame.currentFrameAttacks(),
        frame.currentFrameDamage(),
        frame.gameplayEvents,
        frame.logEvents,
        frame.visualEvents,
    };
}

BattleCommandSinks afterAttackHitSinks(BattleRuntimeState& state, BattleFrameContext& frame)
{
    return {
        state.nextFrame.mutableAttacksForReducer(),
        frame.currentFrameDamage(),
        frame.gameplayEvents,
        frame.logEvents,
        frame.visualEvents,
    };
}

BattleCommandSinks afterDamageLifecycleSinks(BattleRuntimeState& state, BattleFrameContext& frame)
{
    return {
        state.nextFrame.mutableAttacksForReducer(),
        state.nextFrame.mutableDamageForReducer(),
        frame.gameplayEvents,
        frame.logEvents,
        frame.visualEvents,
    };
}

bool reduceFrameGameplayCommand(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    BattleGameplayCommand& command,
    std::vector<int>& attackSoundIds,
    std::vector<BattleFrameRumbleEvent>& rumbles,
    BattleFrameVector<BattleGameplayCommand>& pending,
    BattleCommandSinks sinks)
{
    if (const auto* hp = std::get_if<BattleHpDamageCommand>(&command))
    {
        return CoreDetail::tryAppendFrameDamageTransaction(state, sinks.pendingDamage, *hp);
    }
    if (const auto* mp = std::get_if<BattleMpDamageCommand>(&command))
    {
        return CoreDetail::tryAppendFrameDamageTransaction(state, sinks.pendingDamage, *mp);
    }
    if (const auto* sideEffect = std::get_if<BattleAcceptedHitSideEffectCommand>(&command))
    {
        return CoreDetail::tryAppendFrameDamageTransaction(state, sinks.pendingDamage, *sideEffect);
    }
    if (auto* projectile = std::get_if<BattleProjectileSpawnCommand>(&command))
    {
        assert(projectile->request.provenance.valid());
        assert(projectile->request.castWork.valid());
        sinks.attackSpawns.push_back(std::move(projectile->request));
        return true;
    }
    if (std::holds_alternative<BattleNearbyTrackingProjectilesCommand>(command))
    {
        auto followUps = expandBattleProjectileFollowUpCommands(
            std::span(&command, 1),
            state.projectileFollowUps,
            state.units);
        CoreDetail::reserveTrackedProjectileFollowUps(state, followUps);
        pending.insert(
            pending.end(),
            std::make_move_iterator(followUps.commands.begin()),
            std::make_move_iterator(followUps.commands.end()));
        sinks.visualEvents.insert(
            sinks.visualEvents.end(),
            std::make_move_iterator(followUps.visualEvents.begin()),
            std::make_move_iterator(followUps.visualEvents.end()));
        return true;
    }
    if (const auto* autoUltimate = std::get_if<BattleAutoUltimateCommand>(&command))
    {
        bool submitted{};
        const bool handled = CoreDetail::tryCommitAutoUltimate(
            state,
            frame,
            autoUltimate->unitId,
            autoUltimate->consumeMp,
            autoUltimate->announce,
            pending.get_allocator().resource(),
            attackSoundIds,
            sinks.attackSpawns,
            sinks.gameplayEvents,
            sinks.logEvents,
            sinks.visualEvents, &submitted);
        if (autoUltimate->reportSubmission)
        {
            CoreDetail::appendStatusEventLog(sinks.logEvents, autoUltimate->unitId, autoUltimate->unitId,
                submitted ? "賭運自動絕招已提交" : "賭運自動絕招未提交：沒有可用絕招或合法目標");
            sinks.logEvents.back().statusId = submitted
                ? BattleStatusSemanticId::RecoveryUltimateCommitted : BattleStatusSemanticId::RecoveryUltimateSkipped;
            sinks.logEvents.back().semanticSourceKind = "talent";
            sinks.logEvents.back().semanticSourceName = "賭運";
        }
        return handled;
    }
    if (const auto* knockback = std::get_if<BattleKnockbackCommand>(&command))
    {
        if (CoreDetail::applyKnockbackImpulse(state, *knockback) && knockback->effectSource)
        {
            auto log = CoreDetail::makeEffectLogEvent(state, *knockback->effectSource,
                knockback->targetUnitId, state.movement.frame);
            log.statusId = BattleStatusSemanticId::Knockback;
            log.amount = static_cast<int>(knockback->distance);
            log.secondaryAmount = knockback->lockFrames;
            log.segments = battleLogText(std::format("{}推力（{}距離·{}）",
                knockback->semanticDirection == ForceMoveDirection::TowardSource ? "牽引" : "擊退",
                log.amount, BattleTerms::formatBattleSeconds(log.secondaryAmount)));
            sinks.logEvents.push_back(std::move(log));
            if (knockback->semanticDirection == ForceMoveDirection::TowardSource
                && knockback->effectSource->kind == EffectSourceKind::Magic && knockback->effectSource->sourceId == 79)
            {
                BattleVisualEvent pull;
                pull.type = BattleVisualEventType::PullContact;
                pull.skillId = knockback->effectSource->sourceId;
                pull.sourceUnitId = knockback->effectSource->ownerUnitId;
                pull.targetUnitId = knockback->targetUnitId;
                pull.position = state.units.requireCore(pull.targetUnitId).motion.position;
                pull.velocity = knockback->direction * -1.0f;
                sinks.visualEvents.push_back(std::move(pull));
            }
        }
        return true;
    }
    if (const auto* rumble = std::get_if<BattleRumbleCommand>(&command))
    {
        rumbles.push_back({
            rumble->lowFrequency,
            rumble->highFrequency,
            rumble->durationMs,
        });
        return true;
    }
    assert(false);
    return false;
}

void reduceFrameGameplayCommandsImpl(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    BattleFrameVector<BattleGameplayCommand>& commands,
    std::vector<int>& attackSoundIds,
    std::vector<BattleFrameRumbleEvent>& rumbles,
    BattleCommandSinks sinks)
{
    BattleFrameVector<BattleGameplayCommand> pending = std::move(commands);
    BattleFrameVector<BattleGameplayCommand> unreduced(commands.get_allocator().resource());
    for (std::size_t i = 0; i < pending.size(); ++i)
    {
        if (!reduceFrameGameplayCommand(
            state,
            frame,
            pending[i],
            attackSoundIds,
            rumbles,
            pending,
            sinks))
        {
            unreduced.push_back(std::move(pending[i]));
        }
    }
    commands = std::move(unreduced);
}

bool sameEffectRuleCommandSequence(
    const EffectCommandMetadata& lhs,
    const EffectCommandMetadata& rhs)
{
    return lhs.binding.kind == rhs.binding.kind
        && lhs.binding.sourceId == rhs.binding.sourceId
        && lhs.binding.ownerUnitId == rhs.binding.ownerUnitId
        && lhs.binding.sourceTeam == rhs.binding.sourceTeam
        && lhs.binding.runtimeInstanceId == rhs.binding.runtimeInstanceId
        && lhs.ruleId == rhs.ruleId
        && lhs.event == rhs.event
        && lhs.ruleOrder == rhs.ruleOrder
        && lhs.eventSourceUnitId == rhs.eventSourceUnitId
        && lhs.executionLane == rhs.executionLane
        && lhs.producerActionOrder == rhs.producerActionOrder
        && lhs.behaviorRuleOrder == rhs.behaviorRuleOrder
        && ((!lhs.statusContribution && !rhs.statusContribution)
            || (lhs.statusContribution && rhs.statusContribution
                && lhs.statusContribution->holderUnitId
                    == rhs.statusContribution->holderUnitId
                && lhs.statusContribution->kind
                    == rhs.statusContribution->kind
                && lhs.statusContribution->appliedSequence
                    == rhs.statusContribution->appliedSequence));
}

bool modifierApplicationShouldCue(
    BattleModifierApplyOutcome outcome,
    int stackCount)
{
    switch (outcome)
    {
    case BattleModifierApplyOutcome::Applied:
    case BattleModifierApplyOutcome::Replaced:
        return true;
    case BattleModifierApplyOutcome::StackChanged:
        return stackCount == 1;
    case BattleModifierApplyOutcome::Refreshed:
    case BattleModifierApplyOutcome::KeptStronger:
    case BattleModifierApplyOutcome::BlockedByStatusShield:
        return false;
    }
    assert(false);
    return false;
}

bool isProtectionAttribute(BattleAttribute attribute)
{
    switch (attribute)
    {
    case BattleAttribute::Defence:
    case BattleAttribute::DodgeChance:
    case BattleAttribute::BlockChance:
    case BattleAttribute::DamageReduction:
    case BattleAttribute::StaggerResistance:
    case BattleAttribute::ProjectileReflectChance:
    case BattleAttribute::SkillReflectPercent:
    case BattleAttribute::CounterUltimateBlockChance:
        return true;
    default:
        return false;
    }
}

BattleSemanticCueFamily statusCueFamily(BattleStatusKind status)
{
    switch (status)
    {
    case BattleStatusKind::Huagong:
    case BattleStatusKind::Poison:
    case BattleStatusKind::ColdPoison:
        return BattleSemanticCueFamily::Poison;
    case BattleStatusKind::Bleed:
        return BattleSemanticCueFamily::Bleed;
    case BattleStatusKind::Stun:
    case BattleStatusKind::MpBlocked:
    case BattleStatusKind::Blinded:
        return BattleSemanticCueFamily::Control;
    case BattleStatusKind::WitheredBone:
    case BattleStatusKind::SevenStarMark:
    case BattleStatusKind::NeutralizeForce:
        return BattleSemanticCueFamily::Curse;
    case BattleStatusKind::NextAttackMiss:
    case BattleStatusKind::DamageBlockLayer:
    case BattleStatusKind::SingleHitCapLayer:
    case BattleStatusKind::Shadowless:
    case BattleStatusKind::SwordGuard:
        return BattleSemanticCueFamily::Protection;
    case BattleStatusKind::BattleSpirit:
    case BattleStatusKind::TrueQi:
    case BattleStatusKind::PoisonExplosion:
    case BattleStatusKind::NextAttackCritical:
    case BattleStatusKind::Berserk:
        return BattleSemanticCueFamily::Positive;
    case BattleStatusKind::Count:
        break;
    }
    assert(false);
    return BattleSemanticCueFamily::Curse;
}

void queueSemanticCue(
    BattleFrameContext& frame,
    const EffectCommandMetadata& metadata,
    int targetUnitId,
    BattleSemanticCueFamily family)
{
    if (metadata.event != EffectEvent::BattleInitialized)
    {
        frame.queueSemanticCue(targetUnitId, family);
    }
}

void queueStatusApplyCue(
    BattleFrameContext& frame,
    const EffectCommandMetadata& metadata,
    BattleStatusKind kind,
    int requestedStacks,
    const BattleStatusApplyResult& result)
{
    switch (result.outcome)
    {
    case BattleStatusApplyOutcome::BlockedByStatusShield:
    case BattleStatusApplyOutcome::BlockedByStaggerShield:
    case BattleStatusApplyOutcome::BlockedByControlImmunity:
        queueSemanticCue(
            frame,
            metadata,
            metadata.targetUnitId,
            BattleSemanticCueFamily::Protection);
        return;
    case BattleStatusApplyOutcome::Applied:
    case BattleStatusApplyOutcome::Replaced:
        break;
    case BattleStatusApplyOutcome::StackChanged:
        // Cue only the primary application; later stack or frame growth stays silent.
        if (!result.applied || result.value > requestedStacks)
        {
            return;
        }
        break;
    case BattleStatusApplyOutcome::Refreshed:
    case BattleStatusApplyOutcome::KeptStronger:
    case BattleStatusApplyOutcome::TargetDead:
        return;
    }
    queueSemanticCue(frame, metadata, metadata.targetUnitId, statusCueFamily(kind));
}

void handlePassthroughEffectCommand(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const EffectCommandMetadata& metadata,
    const EffectCommandValue& value,
    const EffectExecutionInputs& context,
    void (*reduceFn)(BattleRuntimeState&, BattleFrameContext&, std::vector<BattlePendingDamageIntent>&, const EffectCommand&, BattleEffectCommandReduction*))
{
    if (const auto* attack = std::get_if<ModifyAttackEffectCommand>(&value))
    {
        if (!attack->activationLog.empty()
            && std::ranges::none_of(frame.logEvents, [&](const BattleLogEvent& log)
            {
                return log.frame == context.frame
                    && log.category == BattleLogCategory::Cast
                    && log.targetUnitId == metadata.targetUnitId
                    && log.semanticSourceTeam == metadata.binding.sourceTeam
                    && log.semanticSourceKind == CoreDetail::effectSourceKindName(metadata.binding.kind)
                    && log.skillName == attack->activationLog;
            }))
        {
            auto log = CoreDetail::makeEffectLogEvent(
                state,
                metadata.binding,
                metadata.targetUnitId,
                context.frame);
            log.category = BattleLogCategory::Cast;
            log.skillName = attack->activationLog;
            log.segments = logSegments(
                "觸發",
                std::pair{BattleLogTextTone::SkillName, attack->activationLog});
            frame.logEvents.push_back(std::move(log));
        }
    }
    else if (const auto* move = std::get_if<ForceMoveEffectCommand>(&value))
    {
        const auto& source = state.units.requireCore(metadata.binding.ownerUnitId);
        const auto& target = state.units.requireCore(metadata.targetUnitId);
        auto direction = target.motion.position - source.motion.position;
        if (move->action.direction == ForceMoveDirection::TowardSource)
        {
            direction *= -1.0f;
        }
        if (direction.norm() <= 0.01)
        {
            direction = { 1, 0, 0 };
        }
        frame.queueCommand(BattleKnockbackCommand{
            .targetUnitId = target.id,
            .direction = direction,
            .distance = move->action.distancePixels > 0
                ? static_cast<double>(move->action.distancePixels)
                : move->action.distanceTiles * state.gridTransform.tileWidth,
            .lockFrames = move->action.lockFrames,
            .semanticDirection = move->action.direction,
            .collision = move->action.collision,
            .blocked = move->action.blocked,
            .effectSource = metadata.binding,
        });
    }
    else if (const auto* cast = std::get_if<ModifyCastEffectCommand>(&value))
    {
        if (cast->autoUltimate)
        {
            frame.queueCommand(BattleAutoUltimateCommand{
                metadata.targetUnitId,
                cast->autoUltimate->consumeMp,
                cast->autoUltimate->announce,
            });
        }
    }
    else if (const auto* machine = std::get_if<StateMachineEffectCommand>(&value))
    {
        const auto* opening = std::get_if<OpeningRangedRepositionAction>(&machine->value);
        assert(opening);
        if (const auto moved = CoreDetail::applyOpeningRangedReposition(state, frame, metadata.binding))
        {
            auto stunMetadata = metadata;
            stunMetadata.binding.ownerUnitId = moved->pullerUnitId;
            stunMetadata.targetUnitId = moved->unitId;
            const ApplyStatusAction stun{
                .status = BattleStatusKind::Stun,
                .durationFrames = opening->stunFrames,
                .reapplication = StatusReapplicationPolicy::KeepLongerDuration,
            };
            const EffectCommand status{
                .metadata = stunMetadata,
                .value = prepareStatusApplication(stun, stun.durationFrames, {}),
                .execution = context,
            };
            reduceFn(state, frame, pendingDamage, status, nullptr);
        }
    }
}

void reduceEffectCommandImpl(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const EffectCommand& command,
    BattleEffectCommandReduction* reductionReceipt)
{
    const auto& context = command.execution;
    auto reduction = BattleEffectCommandSystem().reduce(
        state,
        command);
    assert(reduction.entries.size() == 1);
    const auto& entry = reduction.entries.front();
    std::visit(Overloaded{
        [&](const BattleSkippedEffectResult&) {},
        [&](const BattleRoutedEffectCommand<ModifyDamageEffectCommand>&) {},
        [&](const BattleRoutedEffectCommand<ModifyHealTransactionEffectCommand>&) {},
        [&](const BattlePassthroughEffectResult&)
        {
            handlePassthroughEffectCommand(
                state,
                frame,
                pendingDamage,
                entry.metadata,
                command.value,
                context,
                reduceEffectCommandImpl);
        },
        [&](const BattleAttributeEffectResult& attribute)
        {
            const bool maintainedEveryFrame = entry.metadata.event == EffectEvent::FrameAdvanced
                && attribute.modifier.expiresFrameExclusive
                && *attribute.modifier.expiresFrameExclusive == context.frame + 1;
            if (attribute.applied && !maintainedEveryFrame)
            {
                CoreDetail::appendAttributeModifierLog(
                    state,
                    frame.logEvents,
                    entry.metadata,
                    attribute.modifier,
                    context.frame);
            }
            if (attribute.outcome == BattleModifierApplyOutcome::BlockedByStatusShield)
            {
                queueSemanticCue(
                    frame,
                    entry.metadata,
                    entry.metadata.targetUnitId,
                    BattleSemanticCueFamily::Protection);
            }
            // Suppress cues for 1-frame attributes refreshed every frame; expiring and reapplying is not a new buff.
            else if (modifierApplicationShouldCue(
                         attribute.outcome,
                         attribute.modifier.stackCount)
                && !maintainedEveryFrame)
            {
                const auto family = attribute.modifier.negative
                    ? BattleSemanticCueFamily::Curse
                    : attribute.modifier.attribute == BattleAttribute::GuaranteedHit
                        ? BattleSemanticCueFamily::SwordIntent
                    : (isProtectionAttribute(attribute.modifier.attribute)
                        ? BattleSemanticCueFamily::Protection
                        : BattleSemanticCueFamily::Positive);
                queueSemanticCue(frame, entry.metadata, entry.metadata.targetUnitId, family);
            }
        },
        [&](const BattleDamageModifierEffectResult& modifier)
        {
            if (modifier.applied)
            {
                CoreDetail::appendDamageModifierLog(
                    state,
                    frame.logEvents,
                    entry.metadata,
                    modifier.modifier,
                    context.frame);
            }
            if (modifier.outcome == BattleModifierApplyOutcome::BlockedByStatusShield)
            {
                queueSemanticCue(
                    frame,
                    entry.metadata,
                    entry.metadata.targetUnitId,
                    BattleSemanticCueFamily::Protection);
            }
            else if (modifierApplicationShouldCue(
                         modifier.outcome,
                         modifier.modifier.stackCount))
            {
                const auto family = modifier.modifier.negative
                    ? BattleSemanticCueFamily::Curse
                    : (modifier.modifier.perspective == DamageModifierPerspective::Incoming
                        ? BattleSemanticCueFamily::Protection
                        : BattleSemanticCueFamily::Positive);
                queueSemanticCue(frame, entry.metadata, entry.metadata.targetUnitId, family);
            }
        },
        [&](const BattleDamageAbsorptionEffectResult& absorption)
        {
            auto log = CoreDetail::makeEffectLogEvent(state, entry.metadata.binding,
                absorption.absorption.targetUnitId, context.frame);
            log.statusId = BattleStatusSemanticId::DamageAbsorption;
            log.amount = absorption.absorption.absorbedPct;
            const int duration = static_cast<int>(
                absorption.absorption.expiresFrameExclusive - context.frame);
            log.segments = logSegments<BattleLogTextTone::Positive>(
                absorption.outcome == BattleModifierApplyOutcome::Refreshed ? "刷新傷害吸收" : "傷害吸收",
                std::format("{}%（", log.amount),
                durationLogSegment(duration), "）");
            frame.logEvents.push_back(std::move(log));
            if (absorption.outcome == BattleModifierApplyOutcome::BlockedByStatusShield
                || modifierApplicationShouldCue(absorption.outcome, 1))
            {
                queueSemanticCue(
                    frame,
                    entry.metadata,
                    entry.metadata.targetUnitId,
                    BattleSemanticCueFamily::Protection);
            }
        },
        [&](const BattleEffectDamageRequestOutput& damage)
        {
            CoreDetail::appendEffectDamageOutput(state, frame, pendingDamage, damage, context);
        },
        [&](const BattleAreaEffectResult& area)
        {
            CoreDetail::appendAreaLifecycleLogs(state, frame.logEvents, area.area.events, context.frame);
        },
        [&](const BattleResourceEffectResult& heal)
        {
            const auto* resource = std::get_if<ChangeResourceEffectCommand>(&command.value);
            assert(resource);
            CoreDetail::appendEffectResourceLogEvents(
                state,
                frame.logEvents,
                entry.metadata,
                *resource,
                heal,
                context.frame);
            if (heal.heal && heal.heal->appliedAmount > 0)
            {
                auto event = CoreDetail::makeEffectLogEvent(
                    state,
                    entry.metadata.binding,
                    heal.heal->request.targetUnitId,
                    context.frame);
                event.type = BattleLogEventType::Heal;
                event.amount = heal.heal->appliedAmount;
                event.resourceId = BattleResourceSemanticId::HitPoints;
                event.segments = battleLogText("效果治療", BattleLogTextTone::SkillName);
                frame.logEvents.push_back(std::move(event));
                frame.visualEvents.push_back(CoreDetail::roleEffectEvent(
                    heal.heal->request.targetUnitId,
                    KysChess::EFT_HEAL,
                    CoreDetail::CoreRoleStatusEffectFrames));
            }
            if (resource->resource == BattleResource::Shield
                || resource->resource == BattleResource::StatusShield
                || resource->resource == BattleResource::StaggerShield
                || resource->resource == BattleResource::ControlImmunityFrames
                || resource->resource == BattleResource::InvincibilityFrames)
            {
                for (const auto& delta : heal.deltas)
                {
                    if (delta.after > delta.before)
                    {
                        queueSemanticCue(
                            frame,
                            entry.metadata,
                            delta.unitId,
                            BattleSemanticCueFamily::Protection);
                    }
                }
            }
        },
        [&](const BattleStatusApplyEffectResult& status)
        {
            const auto* apply = std::get_if<ApplyStatusEffectCommand>(&command.value);
            assert(apply);
            CoreDetail::appendPoisonEffectLogEvents(
                frame.logEvents,
                entry.metadata,
                *apply,
                status);
            CoreDetail::appendEffectStatusLogEvents(
                state,
                frame.logEvents,
                entry.metadata,
                *apply,
                status.status,
                context.frame);
            queueStatusApplyCue(
                frame,
                entry.metadata,
                apply->status,
                apply->stacks,
                status.status);
        },
        [&](const BattlePoisonSpreadResult& spread)
        {
            for (const auto& application : spread.applications)
            {
                CoreDetail::appendPoisonEffectLogEvents(frame.logEvents,
                    application.metadata, application.command, application.result);
                queueStatusApplyCue(frame, application.metadata, BattleStatusKind::Poison,
                    application.command.stacks, application.result.status);
                if (application.result.status.applied)
                    frame.visualEvents.push_back(CoreDetail::roleEffectEvent(
                        application.metadata.targetUnitId, spread.effectId,
                        CoreDetail::CoreRoleStatusEffectFrames));
            }
        },
        [&](const BattleStatusConsumeEffectResult& consume)
        {
            const auto* commandConsume = std::get_if<ConsumeStatusEffectCommand>(&command.value);
            const auto* commandConsumeThis = std::get_if<ConsumeThisStatusEffectCommand>(
                &command.value);
            assert(commandConsume || commandConsumeThis);
            const int holderUnitId = commandConsumeThis
                ? command.metadata.statusContribution->holderUnitId
                : command.metadata.targetUnitId;
            CoreDetail::appendStatusConsumptionLog(state, frame.logEvents, holderUnitId, consume.status, context.frame);
            const auto* depletedCommand = commandConsume
                ? &commandConsume->whenDepleted
                : &commandConsumeThis->whenDepleted;
            if (consume.depletedStatus && *depletedCommand)
            {
                CoreDetail::appendEffectStatusLogEvents(state, frame.logEvents, entry.metadata,
                    **depletedCommand, *consume.depletedStatus, context.frame);
                queueStatusApplyCue(
                    frame,
                    entry.metadata,
                    (*depletedCommand)->status,
                    (*depletedCommand)->stacks,
                    *consume.depletedStatus);
            }
        },
        [&](const BattleStatusRemoveEffectResult& remove)
        {
            const auto appendRemoval = [&](std::string description)
            {
                auto log = CoreDetail::makeEffectLogEvent(state, entry.metadata.binding, entry.metadata.targetUnitId, context.frame);
                log.statusId = BattleStatusSemanticId::StatusRemoved;
                log.amount = 1;
                log.segments = battleLogText("移除：" + description, BattleLogTextTone::Positive);
                frame.logEvents.push_back(std::move(log));
            };
            for (const auto kind : remove.status.removedStatuses)
                appendRemoval(std::string(battleStatusLabel(kind)));
            for (const auto& modifier : remove.removedAttributeModifiers)
                appendRemoval(CoreDetail::attributeModifierText(modifier.attribute, modifier.operation,
                    CoreDetail::stackedModifierAmount(modifier.amount, modifier.stackCount)));
            for (const auto& modifier : remove.removedDamageModifiers)
                appendRemoval(CoreDetail::damageModifierText(modifier.perspective, modifier.operation,
                    CoreDetail::stackedModifierAmount(modifier.amount, modifier.stackCount)));
            if (remove.status.currentActionStaggerCleared
                && !std::ranges::contains(remove.status.removedStatuses, BattleStatusKind::Stun))
                appendRemoval("當前硬直");
            if (remove.status.removedCount > 0
                || remove.status.currentActionStaggerCleared
                || !remove.removedAttributeModifiers.empty()
                || !remove.removedDamageModifiers.empty())
            {
                queueSemanticCue(
                    frame,
                    entry.metadata,
                    entry.metadata.targetUnitId,
                    BattleSemanticCueFamily::Cleanse);
            }
        },
    }, entry.value);
    if (reductionReceipt)
    {
        reductionReceipt->entries.push_back(std::move(reduction.entries.front()));
    }
}

void registerEffectDamageContinuation(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::size_t firstDamageIndex,
    std::vector<EffectCommand> commands)
{
    assert(firstDamageIndex < pendingDamage.size());
    assert(!commands.empty());
    const auto transactionCount = pendingDamage.size() - firstDamageIndex;
    assert(transactionCount <= static_cast<std::size_t>(std::numeric_limits<int>::max()));

    const std::uint64_t continuationId =
        state.effectIntegration.nextDamageContinuationId++;
    const auto [continuation, inserted] =
        state.effectIntegration.damageContinuations.emplace(
            continuationId,
            BattleEffectDamageContinuationRuntime{
                .remainingDamageTransactions = static_cast<int>(transactionCount),
                .commandBatch = {
                    .commands = std::move(commands),
                },
            });
    assert(inserted);
    (void)continuation;
    for (std::size_t index = firstDamageIndex; index < pendingDamage.size(); ++index)
    {
        assert(pendingDamage[index].effectCommandContinuationId == 0);
        pendingDamage[index].effectCommandContinuationId = continuationId;
    }
}

bool isEnemyTopDebuffSource(
    const BattleRuntimeState& state,
    const EffectSourceBinding& binding)
{
    if (binding.kind != EffectSourceKind::Combo)
    {
        return false;
    }
    const auto source = state.effectSourceNames.find({ binding.kind, binding.sourceId });
    return source != state.effectSourceNames.end() && source->second == "陰險";
}

void appendEnemyTopDebuffReportEvents(
    BattleRuntimeState& state,
    int frame,
    std::vector<BattleLogEvent>& logEvents)
{
    decltype(state.effectIntegration.reportedEnemyTopDebuffs) current;
    for (const auto& modifier : state.effectCommands.attributeModifiers)
    {
        if (!isEnemyTopDebuffSource(state, modifier.binding)
            || (modifier.expiresFrameExclusive && frame >= *modifier.expiresFrameExclusive)
            || !state.units.requireCore(modifier.targetUnitId).alive)
        {
            continue;
        }
        assert(modifier.operation == AttributeOperation::FlatAdd);
        assert(modifier.amount <= 0);
        assert(modifier.attribute == BattleAttribute::Attack || modifier.attribute == BattleAttribute::Defence);
        auto& total = current[{ modifier.targetUnitId, modifier.attribute }];
        if (total.sourceTeam < 0)
        {
            total.sourceTeam = modifier.binding.sourceTeam;
        }
        else
        {
            assert(total.sourceTeam == modifier.binding.sourceTeam);
        }
        total.value += modifier.amount * modifier.stackCount;
    }

    std::set<std::pair<int, BattleAttribute>> targets;
    for (const auto& [key, _] : current)
    {
        targets.insert(key);
    }
    for (const auto& [key, _] : state.effectIntegration.reportedEnemyTopDebuffs)
    {
        targets.insert(key);
    }

    decltype(current) nextReported;
    for (const auto& key : targets)
    {
        const auto [targetUnitId, attribute] = key;
        const auto active = current.find(key);
        const auto previous = state.effectIntegration.reportedEnemyTopDebuffs.find(key);
        const int previousValue = previous == state.effectIntegration.reportedEnemyTopDebuffs.end()
            ? 0
            : previous->second.value;
        int newValue{};
        int sourceTeam = previous == state.effectIntegration.reportedEnemyTopDebuffs.end()
            ? -1
            : previous->second.sourceTeam;
        if (active != current.end())
        {
            newValue = active->second.value;
            sourceTeam = active->second.sourceTeam;
            nextReported.emplace(key, BattleEnemyTopDebuffReportState{
                .value = newValue,
                .sourceTeam = sourceTeam,
            });
        }
        if (newValue == previousValue)
        {
            continue;
        }
        if (!state.units.requireCore(targetUnitId).alive && newValue == 0)
        {
            continue;
        }

        BattleLogEvent event;
        event.type = BattleLogEventType::Status;
        event.frame = frame;
        event.targetUnitId = targetUnitId;
        event.amount = newValue - previousValue;
        event.previousAmount = previousValue;
        event.newAmount = newValue;
        event.statusId = attribute == BattleAttribute::Attack
            ? BattleStatusSemanticId::EnemyTopAttackDebuff
            : BattleStatusSemanticId::EnemyTopDefenceDebuff;
        event.semanticSourceTeam = sourceTeam;
        event.semanticSourceKind = "combo";
        event.semanticSourceName = "陰險";
        event.segments = battleLogText(
            std::format("陰險：{}{:+}", attribute == BattleAttribute::Attack ? "攻擊" : "防禦", event.amount),
            BattleLogTextTone::Negative);
        logEvents.push_back(std::move(event));
    }
    state.effectIntegration.reportedEnemyTopDebuffs = std::move(nextReported);
}

void queueFreeChildCast(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    const BattleCastLifecycleEvent& lifecycleEvent,
    const BattleEffectCastRuntimeContext& parentContext,
    const BattleEffectFreeAdditionalCast& freeCast,
    std::span<const EffectCommand> commands,
    std::pmr::memory_resource* frameMemoryResource)
{
    const auto child = state.castLifecycle.beginChildCast(
        lifecycleEvent.provenance.castId,
        {
            .sourceUnitId = lifecycleEvent.provenance.sourceUnitId,
            .magicId = parentContext.skill.id,
            .ultimate = lifecycleEvent.provenance.ultimate,
            .origin = CastOriginKind::FreeRepeat,
            .propagation = freeCast.propagation,
        });
    BattlePendingCastAction pending;
    pending.targetUnitId = freeCast.targetUnitId >= 0
        ? freeCast.targetUnitId
        : parentContext.originalTargetUnitId;
    pending.operationType = parentContext.operationType;
    pending.skillPlan = CoreDetail::makePendingCastSkillPlan(parentContext.skill);
    pending.effectCast = child;
    auto input = CoreDetail::tryMakeRuntimeCastInputForPendingCast(
        state,
        pending,
        frameMemoryResource);
    if (!input)
    {
        state.castLifecycle.cancelPlannedCast(child, state.movement.frame);
        return;
    }

    std::vector<EffectCommand> childCommands;
    for (const auto& command : commands)
    {
        const auto& candidate = command.metadata;
        const auto& source = freeCast.metadata;
        if (candidate.binding.kind == source.binding.kind
            && candidate.binding.sourceId == source.binding.sourceId
            && candidate.binding.ownerUnitId == source.binding.ownerUnitId
            && candidate.binding.sourceTeam == source.binding.sourceTeam
            && candidate.binding.runtimeInstanceId == source.binding.runtimeInstanceId
            && candidate.ruleId == source.ruleId
            && candidate.event == source.event
            && candidate.ruleOrder == source.ruleOrder
            && candidate.targetOrder == source.targetOrder
            && candidate.targetUnitId == source.targetUnitId)
        {
            childCommands.push_back(command);
        }
    }
    const auto preparation = BattleEffectAttackCastSystem().prepareCast(
        *input,
        child.provenance.ultimate,
        childCommands);
    const auto& childSkill = CoreDetail::selectedCastSkill(*input, child.provenance.ultimate);
    if (parentContext.operationType == BattleOperationType::Dash && !preparation.rangeMode)
    {
        pending.operationType = BattleOperationType::Dash;
    }
    else
    {
        pending.operationType = childSkill.operation() != BattleOperationType::None
            ? childSkill.operation()
            : parentContext.operationType;
    }
    auto cast = BattleCastPlanner().commitSelectedCast(
        *input,
        childSkill,
        child.provenance.ultimate,
        pending.operationType);
    BattleEffectAttackApplyState effectAttackState{
        .nextSharedHitGroupId = state.effectIntegration.nextSharedHitGroupId,
    };
    CoreDetail::applyPreparedAndPlannedAttackCommands(
        state,
        *input,
        cast,
        preparation,
        childCommands,
        effectAttackState);
    CoreDetail::stampDerivedChildCastAttacks(freeCast.propagation, cast.attackSpawnRequests);
    CoreDetail::registerCommittedCastContext(
        state,
        child,
        cast.decision.targetUnitId,
        CoreDetail::snapshotEffectResourcesBeforeCast(state),
        childSkill,
        pending.operationType,
        cast.attackSpawnRequests);
    CoreDetail::queueNextFrameAttacks(state, cast.attackSpawnRequests);
    auto log = CoreDetail::makeEffectLogEvent(state, freeCast.metadata.binding,
        cast.decision.targetUnitId, state.movement.frame);
    log.statusId = BattleStatusSemanticId::FreeCast;
    log.skillId = childSkill.id;
    log.skillName = childSkill.name;
    log.segments = battleLogText("免費追加出招：" + childSkill.name, BattleLogTextTone::SkillName);
    frame.logEvents.push_back(std::move(log));
    state.castLifecycle.completeWork(child.commitBarrier);
}

std::optional<BattleAreaVisualStyle> areaVisualStyle(const BattleAreaEffect& area)
{
    if (area.source.kind != EffectSourceKind::Magic)
    {
        return std::nullopt;
    }
    return battleAreaVisualStyleForMagicId(area.source.sourceId);
}



}  // namespace

namespace CoreDetail
{
void appendAreaDamagePulses(BattleRuntimeState& state, BattleFrameContext& frame)
{
    const int currentFrame = state.movement.frame;
    for (const auto& area : state.areas.areas)
    {
        if (!BattleAreaEffectSystem::activeAt(area, currentFrame)) continue;
        for (const auto& modifier : area.modifiers)
        {
            if (modifier.kind != AreaModifierKind::PeriodicDamage) continue;
            const int age = currentFrame - area.createdFrame;
            if (age <= 0 || age % modifier.intervalFrames != 0) continue;
            auto pulse = roleEffectEvent(area.source.ownerUnitId, EFT_CUE_FIRE, 12);
            pulse.roleEffectType = BattleRoleEffectType::FireCue;
            pulse.color = {255, 255, 255, 230};
            frame.visualEvents.push_back(std::move(pulse));
            for (const auto& unit : state.units.all())
            {
                if (!unit.core.alive || unit.core.team == area.sourceTeam
                    || !BattleAreaEffectSystem::containsUnit(area, state.gridTransform,
                        state.units, unit.id(), currentFrame)) continue;
                BattleDamageRequest damage;
                damage.attackerUnitId = area.source.ownerUnitId;
                damage.defenderUnitId = unit.id();
                const auto hpDamage = static_cast<std::int64_t>(unit.core.vitals.maxHp)
                    * modifier.targetMaxHpPercent.flat / 100;
                damage.baseDamage = battleSaturatedInt(modifier.amount.flat + hpDamage);
                damage.damageKind = BattleDamageKind::Effect;
                damage.triggersDefenseEffects = false;
                appendFramePendingDamage(state, frame.currentFrameDamage(), damage,
                    std::nullopt, 0, false, {}, makeEffectDamageOrigin(area.source,
                        area.mergeKey.ruleId, 0, std::nullopt, std::nullopt, std::nullopt));
            }
        }
    }
}


void reduceEffectCommand(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    const EffectCommand& command,
    BattleEffectCommandReduction* reductionReceipt)
{
    reduceEffectCommandImpl(
        state,
        frame,
        pendingDamage,
        command,
        reductionReceipt);
}



void reduceCommandsBeforeMovement(
    BattleRuntimeState& state,
    BattleFrameContext& frame)
{
    reduceFrameGameplayCommandsImpl(
        state,
        frame,
        frame.mutableCommandsForReducer(),
        frame.attackSoundIds,
        frame.rumbles,
        currentFrameSinks(frame));
}

void reduceCommandsBeforeAttacks(BattleRuntimeState& state, BattleFrameContext& frame)
{
    reduceFrameGameplayCommandsImpl(
        state,
        frame,
        frame.mutableCommandsForReducer(),
        frame.attackSoundIds,
        frame.rumbles,
        currentFrameSinks(frame));
}

void reduceCommandsAfterAttackHits(BattleRuntimeState& state, BattleFrameContext& frame)
{
    reduceFrameGameplayCommandsImpl(
        state,
        frame,
        frame.mutableCommandsForReducer(),
        frame.attackSoundIds,
        frame.rumbles,
        afterAttackHitSinks(state, frame));
}

void reduceCommandsAfterDamageLifecycle(BattleRuntimeState& state, BattleFrameContext& frame)
{
    reduceFrameGameplayCommandsImpl(
        state,
        frame,
        frame.mutableCommandsForReducer(),
        frame.attackSoundIds,
        frame.rumbles,
        afterDamageLifecycleSinks(state, frame));
}

void completeCastCommitBarriers(
    BattleRuntimeState& state,
    BattleFrameContext& frame)
{
    for (CastWorkToken barrier : frame.drainCastCommitBarriers())
    {
        state.castLifecycle.completeWork(barrier);
    }
}

void dispatchReadyCastLifecycleEffects(
    BattleRuntimeState& state,
    BattleFrameContext& frame)
{
    for (;;)
    {
        auto events = state.castLifecycle.drainReadyEvents(state.movement.frame);
        if (events.empty())
        {
            break;
        }
        for (const auto& event : events)
        {
            if (event.type == BattleCastLifecycleEventType::CastSettled)
            {
                state.attacks.releaseCastContactSuppression(
                    event.provenance.castId);
            }
            const auto contextIt = state.effectIntegration.casts.find(
                event.provenance.castId);
            if (contextIt == state.effectIntegration.casts.end())
            {
                assert(event.provenance.propagation
                        == CastPropagationPolicy::NoEffectRules
                    || event.provenance.propagation
                        == CastPropagationPolicy::SourceHitRulesOnly);
                continue;
            }
            const auto& castContext = contextIt->second;
            auto dispatched = BattleEffectEventBridge().dispatchCastLifecycleEvent(
                state,
                nextEffectEventHeader(state, event.provenance.sourceUnitId),
                event,
                {
                    .originalTargetUnitId = castContext.originalTargetUnitId,
                    .resourcesBeforeCast = castContext.resourcesBeforeCast,
                });

            if (event.type == BattleCastLifecycleEventType::CastContinuation)
            {
                BattleCastInput preparationInput(frame.frameMemoryResource());
                preparationInput.config = state.action.castConfig;
                preparationInput.geometry = state.action.castGeometry;
                preparationInput.unit.id = event.provenance.sourceUnitId;
                preparationInput.unit.mp = state.units.requireCore(
                    event.provenance.sourceUnitId).vitals.mp;
                preparationInput.unit.maxMp = state.units.requireCore(
                    event.provenance.sourceUnitId).vitals.maxMp;
                preparationInput.normalSkill = castContext.skill;
                preparationInput.ultimateSkill = castContext.skill;
                const auto preparation = BattleEffectAttackCastSystem().prepareCast(
                    preparationInput,
                    dispatched.commands);
                for (const auto& freeCast : preparation.freeAdditionalCasts)
                {
                    queueFreeChildCast(
                        state,
                        frame,
                        event,
                        castContext,
                        freeCast,
                        dispatched.commands,
                        frame.frameMemoryResource());
                }
            }

            frame.queueEffectCommands(std::move(dispatched.commands));
            reduceEffectCommandBatches(
                state,
                frame,
                state.nextFrame.mutableDamageForReducer());

            if (event.type == BattleCastLifecycleEventType::CastSettled)
            {
                state.effectIntegration.casts.erase(event.provenance.castId);
                std::erase_if(
                    state.effectIntegration.appliedPerCastDamage,
                    [&](const BattleEffectPerCastDamageKey& key)
                    {
                        return key.castId == event.provenance.castId;
                    });
            }
        }
    }
}

void emitPresentationFrame(BattleRuntimeState& state, BattleFrameContext& frame)
{
    auto& result = frame.result;
    auto& gameplayEvents = frame.gameplayEvents;
    auto& logEvents = frame.logEvents;
    auto& visualEvents = frame.visualEvents;

    for (const auto& cue : frame.drainSemanticCues())
    {
        visualEvents.push_back(semanticCueEvent(cue));
    }

    BattlePresentationFrame presentationFrame;
    presentationFrame.frame = state.movement.frame;
    const auto resolveEventFrame = [snapshotFrame = state.movement.frame](auto& event)
    {
        assert(event.frame == BattlePresentationCurrentFrame || event.frame >= 0);
        if (event.frame == BattlePresentationCurrentFrame)
        {
            event.frame = snapshotFrame;
        }
    };

    for (auto& event : gameplayEvents)
    {
        resolveEventFrame(event);
    }
    for (auto& event : visualEvents)
    {
        resolveEventFrame(event);
    }
    for (auto& event : logEvents)
    {
        resolveEventFrame(event);
    }
    presentationFrame.gameplayEvents = std::move(gameplayEvents);
    presentationFrame.visualEvents = std::move(visualEvents);
    presentationFrame.logEvents = std::move(logEvents);
    presentationFrame.areas.reserve(state.areas.areas.size());
    for (const auto& area : state.areas.areas)
    {
        const auto style = areaVisualStyle(area);
        if (!style || !BattleAreaEffectSystem::activeAt(area, state.movement.frame))
        {
            continue;
        }
        const auto pulse = std::ranges::find(area.modifiers,
            AreaModifierKind::PeriodicDamage, &AreaModifier::kind);
        presentationFrame.areas.push_back({
            .areaId = area.id.value,
            .sourceUnitId = area.source.ownerUnitId,
            .sourceTeam = area.sourceTeam,
            .center = BattleAreaEffectSystem::center(area, state.units),
            .radiusTiles = area.geometry.radiusTiles,
            .tileWidth = state.gridTransform.tileWidth,
            .style = *style,
            .createdFrame = area.createdFrame,
            .expiresFrameExclusive = area.expiresFrameExclusive,
            .pulseIntervalFrames = pulse == area.modifiers.end() ? 0 : pulse->intervalFrames,
        });
    }
    presentationFrame.gameplayEvents.reserve(
        presentationFrame.gameplayEvents.size() + frame.attackEvents.size());
    presentationFrame.visualEvents.reserve(
        presentationFrame.visualEvents.size() + frame.attackEvents.size() * 3);

    const auto appendGameplayEvent = [&](BattleGameplayEvent event)
    {
        resolveEventFrame(event);
        presentationFrame.gameplayEvents.push_back(std::move(event));
    };
    for (const auto& event : frame.attackEvents)
    {
        appendGameplayEvent(toGameplayEvent(event, state.attacks));
        appendVisualEvents(event, state.attacks, state.movement.frame, presentationFrame.visualEvents);
    }
    presentationFrame.attackSoundIds = std::move(frame.attackSoundIds);
    presentationFrame.rumbles = std::move(frame.rumbles);
    presentationFrame.blinkSoundCount = frame.blinkSoundCount;
    result = std::move(presentationFrame);
}

void applyRuntimeUnitMpDelta(BattleRuntimeState& state, BattleRuntimeUnit& unit, int mpDelta)
{
    if (mpDelta > 0)
    {
        unit.vitals.mp += adjustedRuntimeMpRestore(state, unit.id, mpDelta);
    }
    else if (mpDelta < 0)
    {
        unit.vitals.mp += mpDelta;
    }
    unit.vitals.mp = std::clamp(unit.vitals.mp, 0, unit.vitals.maxMp);
}

void reduceEffectCommandBatches(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::uint64_t reductionReceiptId,
    BattleEffectCommandReduction* reductionReceipt)
{
    assert((reductionReceiptId == 0) == (reductionReceipt == nullptr));
    while (true)
    {
        auto queued = std::exchange(
            state.effectIntegration.queuedCommandBatches,
            {});
        for (auto& batch : queued)
        {
            frame.queueEffectCommands(std::move(batch.commands));
        }

        auto batches = frame.drainEffectCommandBatches();
        if (batches.empty())
        {
            return;
        }
        for (auto& batch : batches)
        {
            const auto batchCommands = batch.mutableCommands();
            std::size_t ruleBegin{};
            while (ruleBegin < batchCommands.size())
            {
                std::size_t ruleEnd = ruleBegin + 1;
                while (ruleEnd < batchCommands.size()
                       && sameEffectRuleCommandSequence(
                           batchCommands[ruleBegin].metadata,
                           batchCommands[ruleEnd].metadata))
                {
                    ++ruleEnd;
                }

                std::size_t actionBegin = ruleBegin;
                while (actionBegin < ruleEnd)
                {
                    const std::uint32_t actionOrder =
                        batchCommands[actionBegin].metadata.actionOrder;
                    std::size_t actionEnd = actionBegin + 1;
                    while (actionEnd < ruleEnd
                           && batchCommands[actionEnd].metadata.actionOrder == actionOrder)
                    {
                        ++actionEnd;
                    }

                    const std::size_t firstDamageIndex = pendingDamage.size();
                    for (std::size_t index = actionBegin; index < actionEnd; ++index)
                    {
                        reduceEffectCommand(
                            state,
                            frame,
                            pendingDamage,
                            batchCommands[index],
                            batch.reductionReceiptId == reductionReceiptId
                                ? reductionReceipt
                                : nullptr);
                    }
                    if (pendingDamage.size() > firstDamageIndex
                        && actionEnd < ruleEnd)
                    {
                        std::vector<EffectCommand> continuationCommands;
                        continuationCommands.reserve(ruleEnd - actionEnd);
                        for (std::size_t index = actionEnd; index < ruleEnd; ++index)
                        {
                            continuationCommands.push_back(
                                std::move(batchCommands[index]));
                        }
                        registerEffectDamageContinuation(
                            state,
                            pendingDamage,
                            firstDamageIndex,
                            std::move(continuationCommands));
                        break;
                    }
                    actionBegin = actionEnd;
                }
                ruleBegin = ruleEnd;
            }
        }
    }
}

std::vector<BattleFrameEffectCommandBatch> dispatchFrameAdvancedEffects(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    int upcomingFrame)
{
    assert(upcomingFrame == state.movement.frame + 1);
    assert(!state.units.empty());
    std::vector<BattleFrameEffectCommandBatch> deferredAutoUltimateBatches;
    const auto& placeholderOwner = state.units.all().front().core;
    auto eventHeader = nextEffectEventHeader(state, placeholderOwner.id);
    eventHeader.executionFrame = upcomingFrame;
    const auto event = BattleEffectEventBridge().makeEvent(
        state,
        std::move(eventHeader),
        EffectEvent::FrameAdvanced,
        FrameTickEventData{
            .deltaFrames = 1,
            .periodOrdinal = static_cast<std::uint64_t>(upcomingFrame),
        });
    auto dispatched = BattleEffectEventBridge().dispatchFrameAdvanced(state, event);
    for (auto& command : dispatched.commands)
    {
        const auto* modifyCast = std::get_if<ModifyCastEffectCommand>(
            &command.value);
        if (modifyCast && modifyCast->autoUltimate)
        {
            deferredAutoUltimateBatches.push_back({
                std::move(command),
            });
        }
        else
        {
            frame.queueEffectCommand(std::move(command));
        }
    }
    reduceEffectCommandBatches(state, frame, frame.currentFrameDamage());
    appendEnemyTopDebuffReportEvents(state, upcomingFrame, frame.logEvents);
    return deferredAutoUltimateBatches;
}

void applyLateFrameMpRestores(BattleRuntimeState& state, BattleFrameContext& frame)
{
    auto restores = frame.drainLateMpRestores();
    for (const auto& restore : restores)
    {
        applyFrameMpRestore(
            state,
            restore.unitId,
            restore.amount,
            restore.reason,
            frame.logEvents);
    }
}

CastPropagationPolicy derivedAttackPropagation(
    const BattleAttackProvenance& sourceAttack)
{
    assert(sourceAttack.valid());
    return sourceAttack.propagation == CastPropagationPolicy::SourceRules
        ? CastPropagationPolicy::SourceHitRulesOnly
        : sourceAttack.propagation;
}



void advanceRuntimeUnits(BattleRuntimeState& state)
{
    for (auto& unitRecord : state.units.live())
    {
        auto& unit = unitRecord.core;
        assert(unit.id >= 0);
        unitRecord.advanceFrameTick({
            .frame = state.movement.frame,
            .mpRegenIntervalFrames = 3,
            .physicalPowerRegenIntervalFrames = 3,
            .mpRecoveryBonusPct = mpRecoveryBonusPct(state, unit.id),
        });
    }
}

EffectResourcesBeforeCastSnapshot snapshotEffectResourcesBeforeCast(
    const BattleRuntimeState& state)
{
    std::vector<EffectUnitResourceBeforeCast> result;
    result.reserve(state.units.size());
    for (const auto& record : state.units.all())
    {
        result.push_back({
            .unitId = record.id(),
            .mp = record.core.vitals.mp,
            .maxMp = record.core.vitals.maxMp,
        });
    }
    std::ranges::sort(result, {}, &EffectUnitResourceBeforeCast::unitId);
    return EffectResourcesBeforeCastSnapshot(std::move(result));
}

BattleEffectEventHeaderInput nextEffectEventHeader(
    BattleRuntimeState& state,
    int ownerUnitId,
    EffectFormulaInputs formulaInputs)
{
    assert(ownerUnitId >= 0);
    state.units.requireCore(ownerUnitId);
    return {
        .frame = state.movement.frame,
        .eventOrdinal = state.effectIntegration.nextEventOrdinal++,
        .ownerUnitId = ownerUnitId,
        .formulaInputs = std::move(formulaInputs),
    };
}

BattleCastProvenance plannedEffectCastProvenance(
    int sourceUnitId,
    int magicId,
    bool ultimate)
{
    return {
        .sourceUnitId = sourceUnitId,
        .magicId = magicId,
        .ultimate = ultimate,
        .origin = ultimate ? CastOriginKind::Ultimate : CastOriginKind::Normal,
        .propagation = CastPropagationPolicy::SourceRules,
    };
}

BattleEffectDispatchResult dispatchCastPlannedEffects(
    BattleRuntimeState& state,
    const BattleCastInput& input,
    bool ultimate,
    const EffectResourcesBeforeCastSnapshot& resourcesBeforeCast,
    const BattleCastProvenance& provenance)
{
    const auto& skill = ultimate ? input.ultimateSkill : input.normalSkill;
    if (skill.id < 0)
    {
        return {};
    }

    assert(provenance.valid());
    assert(provenance.sourceUnitId == input.unit.id);
    assert(provenance.magicId == skill.id);
    assert(provenance.ultimate == ultimate);
    auto payload = makeCastPlanEventData(
        input,
        ultimate,
        resourcesBeforeCast,
        &provenance);
    return BattleEffectEventBridge().dispatch(
        state,
        nextEffectEventHeader(state, input.unit.id),
        EffectEvent::CastPlanned,
        std::move(payload));
}

void applyEffectAttackDirectives(
    std::span<BattleAttackSpawnRequest> requests,
    const BattleEffectAttackApplyResult& result)
{
    for (const auto& damage : result.damage)
    {
        assert(damage.requestIndex < requests.size());
        if (damage.overrideStoredInScriptedDamage)
            requests[damage.requestIndex].initial.scriptedDamageSource = damage.metadata.binding;
        if (damage.damageKind)
        {
            requests[damage.requestIndex].initial.damageKind = *damage.damageKind;
        }
    }
    for (const auto& lifecycle : result.lifecycle)
    {
        assert(lifecycle.requestIndex < requests.size());
        auto& request = requests[lifecycle.requestIndex];
        request.provenance.propagation = lifecycle.propagation;
        request.provenance.origin = lifecycle.origin;
        request.provenance.parentAttackId = lifecycle.parentAttackId;
        request.provenance.rootAttack = lifecycle.rootAttack;
    }
}

BattleCastStart beginEffectRootCast(
    BattleCastLifecycle& lifecycle,
    int sourceUnitId,
    int magicId,
    bool ultimate)
{
    return lifecycle.beginRootCast({
        .sourceUnitId = sourceUnitId,
        .magicId = magicId,
        .ultimate = ultimate,
        .origin = ultimate ? CastOriginKind::Ultimate : CastOriginKind::Normal,
        .propagation = CastPropagationPolicy::SourceRules,
    });
}

void cancelEffectRootCast(
    BattleRuntimeState& state,
    const BattleCastStart& start)
{
    assert(start.provenance.valid());
    BattleEffectEventBridge().releaseCastScopedRules(
        state,
        start.provenance.castId);
    state.castLifecycle.cancelPlannedCast(start, state.movement.frame);
}

void reserveEffectAttack(
    BattleCastLifecycle& lifecycle,
    const BattleCastProvenance& parent,
    BattleAttackSpawnRequest& request)
{
    assert(parent.valid());
    assert(!request.provenance.valid());
    assert(!request.castWork.valid());
    assert(request.initial.attackSourceUnitId >= 0);

    std::optional<BattleCastStart> assisted;
    if (request.initial.attackSourceUnitId != parent.sourceUnitId)
    {
        if (parent.magicId == 62 && request.initial.skillId == parent.magicId && parent.ultimate)
            request.initial.jointCasterId = parent.sourceUnitId;
        const auto assistedPropagation = request.provenance.propagation
                == CastPropagationPolicy::NoEffectRules
            ? CastPropagationPolicy::NoEffectRules
            : CastPropagationPolicy::SourceHitRulesOnly;
        assisted = lifecycle.beginChildCast(parent.castId, {
            .sourceUnitId = request.initial.attackSourceUnitId,
            .magicId = request.initial.skillId,
            .origin = CastOriginKind::AssistedAttack,
            .propagation = assistedPropagation,
        });
    }
    const auto reservation = lifecycle.reserveAttack(
        assisted ? assisted->provenance.castId : parent.castId,
        {
            .parentAttackId = request.provenance.parentAttackId,
            .origin = request.provenance.origin,
            .rootAttack = request.provenance.rootAttack,
            .mainProjectile = request.provenance.mainProjectile,
            .sharedHitGroupId = request.provenance.sharedHitGroupId,
            .propagation = request.provenance.propagation,
        });
    request.provenance = reservation.provenance;
    request.castWork = reservation.work;
    if (assisted)
        lifecycle.completeWork(assisted->commitBarrier);
}

void reserveEffectRootCastAttacks(
    BattleCastLifecycle& lifecycle,
    const BattleCastStart& start,
    std::span<BattleAttackSpawnRequest> requests)
{
    for (auto& request : requests)
        reserveEffectAttack(lifecycle, start.provenance, request);
}

std::vector<BattleEffectDispatchResult> dispatchCastCommittedEffects(
    BattleRuntimeState& state,
    const BattlePendingCastAction& pending,
    const BattleCastResult& cast,
    bool scheduledMpBarRelease)
{
    const auto& provenance = pending.effectCast.provenance;
    assert(provenance.valid());
    assert(provenance.sourceUnitId == cast.decision.unitId);
    assert(provenance.ultimate == cast.decision.ultimate);
    CastCommitEventData payload;
    payload.provenance = provenance;
    payload.targetUnitId = cast.decision.targetUnitId;
    const auto resourcesBeforeCast = pending.effectResourcesBeforeCast.values();
    const auto resource = std::ranges::find(
        resourcesBeforeCast,
        provenance.sourceUnitId,
        &EffectUnitResourceBeforeCast::unitId);
    payload.mpBefore = resource != resourcesBeforeCast.end()
        ? resource->mp
        : state.units.requireCore(provenance.sourceUnitId).vitals.mp;
    payload.mpPaid = std::max(0, -cast.mpDelta);
    payload.rangeMode = pending.effectPreparation.rangeMode.value_or(CastRangeMode::Preserve);
    payload.attackPattern = cast.attackPattern;
    payload.resourcesBeforeCast = pending.effectResourcesBeforeCast;
    payload.scheduledMpBarRelease = false;
    std::vector<BattleEffectDispatchResult> result;
    result.push_back(BattleEffectEventBridge().dispatch(
        state,
        nextEffectEventHeader(state, provenance.sourceUnitId),
        EffectEvent::AttackCommitted,
        payload));
    if (cast.decision.ultimate)
    {
        payload.scheduledMpBarRelease = scheduledMpBarRelease;
        result.push_back(BattleEffectEventBridge().dispatch(
            state,
            nextEffectEventHeader(state, provenance.sourceUnitId),
            EffectEvent::UltimateCommitted,
            std::move(payload)));
    }
    return result;
}

void completeEffectDamageContinuation(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    std::vector<BattlePendingDamageIntent>& pendingDamage,
    std::uint64_t continuationId)
{
    if (continuationId == 0)
    {
        return;
    }

    const auto continuation =
        state.effectIntegration.damageContinuations.find(continuationId);
    assert(continuation != state.effectIntegration.damageContinuations.end());
    assert(continuation->second.remainingDamageTransactions > 0);
    if (--continuation->second.remainingDamageTransactions > 0)
    {
        return;
    }

    auto commandBatch = std::move(continuation->second.commandBatch);
    state.effectIntegration.damageContinuations.erase(continuation);
    frame.queueEffectCommands(std::move(commandBatch.commands));
    reduceEffectCommandBatches(state, frame, pendingDamage);
}

std::vector<BattleStatusEvent> advanceStatus(
    BattleRuntimeState& state,
    std::vector<BattlePendingDamageIntent>& pendingDamage)
{
    static_cast<void>(pendingDamage);
    state.status.config.frame = state.movement.frame;
    auto statusTick = BattleStatusSystem(state.status.config).tick(state.units);
    return std::move(statusTick.events);
}

int mpRecoveryBonusPct(BattleRuntimeState& state, int unitId)
{
    return effectAdjustedAttribute(
        state,
        unitId,
        BattleAttribute::MpRecoveryBonus,
        0);
}

}  // namespace CoreDetail

}  // namespace KysChess::Battle
