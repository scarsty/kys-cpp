#include "HeadlessBattleRunner.h"
#include "ChessGameContent.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <type_traits>
#include <variant>

namespace KysChess
{

namespace
{

template <class Range, class Fn>
auto projectRange(const Range& range, Fn&& fn)
{
    using Elem = std::invoke_result_t<Fn, decltype(*std::begin(range))>;
    std::vector<Elem> result;
    if constexpr (std::ranges::sized_range<Range>)
    {
        result.reserve(std::ranges::size(range));
    }
    for (const auto& item : range)
    {
        result.push_back(fn(item));
    }
    return result;
}

template <class Range, class KeyProj, class Fn>
auto projectSortedRange(const Range& range, KeyProj&& keyProj, Fn&& fn)
{
    using Item = std::remove_reference_t<decltype(*std::begin(range))>;
    std::vector<const Item*> ptrs;
    if constexpr (std::ranges::sized_range<Range>)
    {
        ptrs.reserve(std::ranges::size(range));
    }
    for (const auto& item : range)
    {
        ptrs.push_back(&item);
    }
    std::ranges::sort(ptrs, {}, [&](const Item* ptr) { return keyProj(*ptr); });
    return projectRange(ptrs, [&](const Item* ptr) { return fn(*ptr); });
}

auto randomDigest(const auto& random)
{
    return glz::object(
        "seed", random.seed(),
        "rawDrawCount", random.rawDrawCount());
}

auto unitDigest(const Battle::BattleRuntimeUnitRecord& record)
{
    const auto& unit = record.core;
    return glz::object(
        "id", unit.id,
        "realRoleId", unit.realRoleId,
        "team", unit.team,
        "alive", unit.alive,
        "feignedDeathFrames", unit.feignedDeathFrames,
        "vitals", unit.vitals,
        "shield", unit.shield,
        "invincible", unit.invincible,
        "stats", unit.stats,
        "star", unit.star,
        "chessInstanceId", unit.chessInstanceId,
        "meleeGuard", record.meleeGuard);
}

auto statusDigest(int unitId, const Battle::BattleStatusEffectState& status)
{
    return glz::object(
        "unitId", unitId,
        "freezeReductionPct", status.freezeReductionPct,
        "shieldFreezeResPct", status.shieldFreezeResPct,
        "controlImmunityFrames", status.controlImmunityFrames,
        "statusShield", status.statusShield,
        "staggerShield", status.staggerShield,
        "nextStatusSequence", status.nextStatusSequence,
        "statuses", projectRange(status.statuses, [](const auto& contribution)
        {
            return glz::object(
                "kind", contribution.kind,
                "producer", contribution.producer,
                "producerFamily", contribution.producerFamily,
                "familyLocalLimit", contribution.familyLocalLimit,
                "behaviorFingerprint", contribution.behavior
                    ? std::optional{ statusBehaviorContentFingerprint(*contribution.behavior) }
                    : std::nullopt,
                "behaviorRuntime", contribution.behaviorRuntime,
                "sourceUnitId", contribution.sourceUnitId,
                "remainingFrames", contribution.remainingFrames,
                "maximumFrames", contribution.maximumFrames,
                "stacks", contribution.stacks,
                "origin", contribution.origin,
                "appliedSequence", contribution.appliedSequence);
        }));
}

auto areaDigestState(const Battle::BattleAreaEffectState& state)
{
    return glz::object(
        "nextAreaId", state.nextAreaId,
        "areas", projectSortedRange(
            state.areas,
            [](const auto& area) { return area.id.value; },
            [](const auto& area)
            {
                return glz::object(
                    "id", area.id.value,
                    "source", area.source,
                    "sourceTeam", area.sourceTeam,
                    "geometry", area.geometry,
                    "anchorKind", area.anchor.kind,
                    "anchorX", area.anchor.fixedPosition.x,
                    "anchorY", area.anchor.fixedPosition.y,
                    "anchorZ", area.anchor.fixedPosition.z,
                    "anchorSourceUnitId", area.anchor.sourceUnitId,
                    "createdFrame", area.createdFrame,
                    "expiresFrameExclusive", area.expiresFrameExclusive,
                    "sourceDeath", area.sourceDeath,
                    "mergeKey", area.mergeKey,
                    "merge", area.merge,
                    "modifiers", area.modifiers);
            }));
}

auto castProvenanceDigest(const Battle::BattleCastProvenance& provenance)
{
    return glz::object(
        "rootCastId", provenance.rootCastId.value(),
        "castId", provenance.castId.value(),
        "parentCastId", provenance.parentCastId
            ? std::optional{ provenance.parentCastId->value() }
            : std::nullopt,
        "sourceUnitId", provenance.sourceUnitId,
        "magicId", provenance.magicId,
        "ultimate", provenance.ultimate,
        "origin", provenance.origin,
        "defaultPropagation", provenance.propagation);
}

auto workTokenDigest(const Battle::CastWorkToken& token)
{
    return glz::object(
        "workId", token.id.value(),
        "castId", token.castId.value());
}

auto attackProvenanceFields(
    const Battle::BattleCastProvenance& cast,
    CastPropagationPolicy effectivePropagation,
    Battle::BattleAttackOriginKind origin,
    std::optional<std::uint64_t> attackId,
    std::optional<std::uint64_t> parentAttackId,
    int attackOrdinal,
    bool rootAttack,
    bool mainProjectile,
    Battle::SharedHitGroupId sharedHitGroupId,
    std::int64_t hitPotencyBasisPoints)
{
    return glz::object(
        "cast", castProvenanceDigest(cast),
        "effectivePropagation", effectivePropagation,
        "origin", origin,
        "attackId", attackId,
        "parentAttackId", parentAttackId,
        "attackOrdinal", attackOrdinal,
        "rootAttack", rootAttack,
        "mainProjectile", mainProjectile,
        "sharedHitGroupId", sharedHitGroupId,
        "hitPotencyBasisPoints", hitPotencyBasisPoints);
}

auto attackProvenanceDigest(const Battle::BattlePendingAttackProvenance& provenance)
{
    return attackProvenanceFields(
        provenance.cast,
        provenance.propagation,
        provenance.origin,
        std::nullopt,
        provenance.parentAttackId
            ? std::optional{ provenance.parentAttackId->value() }
            : std::nullopt,
        provenance.attackOrdinal,
        provenance.rootAttack,
        provenance.mainProjectile,
        provenance.sharedHitGroupId,
        10'000);
}

auto attackProvenanceDigest(const Battle::BattleAttackProvenance& provenance)
{
    return attackProvenanceFields(
        provenance.cast,
        provenance.propagation,
        provenance.origin,
        provenance.attackId.value(),
        provenance.parentAttackId
            ? std::optional{ provenance.parentAttackId->value() }
            : std::nullopt,
        provenance.attackOrdinal,
        provenance.rootAttack,
        provenance.mainProjectile,
        provenance.sharedHitGroupId,
        provenance.hitPotencyBasisPoints);
}

auto castAggregateDigest(const Battle::CastAggregate& aggregate)
{
    return glz::object(
        "distinctHitUnitIds", std::vector<int>(
            aggregate.distinctHitUnitIds.begin(),
            aggregate.distinctHitUnitIds.end()),
        "highestActualHpDamage", aggregate.highestActualHpDamage,
        "totalActualHpDamage", aggregate.totalActualHpDamage,
        "attacks", projectRange(aggregate.attacksByOrdinal, [](const auto& entry)
        {
            const auto& [ordinal, attack] = entry;
            assert(ordinal == attack.attackOrdinal);
            return glz::object(
                "attackId", attack.attackId.value(),
                "attackOrdinal", attack.attackOrdinal,
                "hitUnitIds", std::vector<int>(
                    attack.hitUnitIds.begin(),
                    attack.hitUnitIds.end()),
                "highestActualHpDamage", attack.highestActualHpDamage,
                "totalActualHpDamage", attack.totalActualHpDamage,
                "finishReason", attack.finishReason);
        }));
}

auto castRuntimeDigest(const Battle::BattleCastRuntime& runtime)
{
    return glz::object(
        "provenance", castProvenanceDigest(runtime.provenance),
        "outstandingWork", runtime.outstandingWork,
        "aggregate", castAggregateDigest(runtime.aggregate),
        "cancelledBeforeCommit", runtime.cancelledBeforeCommit,
        "grantedMeleeGuard", runtime.grantedMeleeGuard,
        "continuationDispatched", runtime.continuationDispatched,
        "settlementQueued", runtime.settlementQueued,
        "settledDispatched", runtime.settledDispatched,
        "continuationFrame", runtime.continuationFrame,
        "settledFrame", runtime.settledFrame,
        "cancelledFrame", runtime.cancelledFrame,
        "terminalReason", runtime.terminalReason);
}

auto castLifecycleDigest(const Battle::BattleCastLifecycle& lifecycle)
{
    const auto snapshot = lifecycle.snapshot();
    return glz::object(
        "terminalState", snapshot.terminalState,
        "battleEndedFrame", snapshot.battleEndedFrame,
        "nextCastId", snapshot.nextCastId,
        "nextWorkId", snapshot.nextWorkId,
        "activeCasts", projectRange(snapshot.activeCasts, [](const auto& cast)
        {
            return glz::object(
                "runtime", castRuntimeDigest(cast.runtime),
                "nextAttackOrdinal", cast.nextAttackOrdinal,
                "rootAttackReserved", cast.rootAttackReserved,
                "parentChildWork", cast.parentChildWork
                    ? std::optional{ workTokenDigest(*cast.parentChildWork) }
                    : std::nullopt,
                "continuationWindowOpen", cast.continuationWindowOpen);
        }),
        "retiredCasts", projectRange(snapshot.retiredCasts, castRuntimeDigest),
        "work", projectRange(snapshot.work, [](const auto& work)
        {
            return glz::object(
                "token", workTokenDigest(work.token),
                "kind", work.kind,
                "attackId", work.attackId
                    ? std::optional{ work.attackId->value() }
                    : std::nullopt,
                "attackOrdinal", work.attackOrdinal);
        }));
}

auto attackPayloadDigest(const Battle::BattleAttackPayload& payload)
{
    return glz::object(
        "attackSourceUnitId", payload.attackSourceUnitId,
        "skillId", payload.skillId,
        "skillName", payload.skillName,
        "skillHurtType", payload.skillHurtType,
        "skillMagicType", payload.skillMagicType,
        "skillEffectId", payload.skillEffectId,
        "skillAttackerActProperty", payload.skillAttackerActProperty,
        "skillMagicPower", payload.skillMagicPower,
        "preferredTargetUnitId", payload.preferredTargetUnitId,
        "requirePreferredTarget", payload.requirePreferredTarget,
        "totalFrame", payload.totalFrame,
        "track", payload.track,
        "through", payload.through,
        "mainExecuteContact", payload.executeContact.mainHit,
        "secondaryExecuteContact", payload.executeContact.secondaryHit,
        "nativeBouncesRemaining", payload.bounces.native,
        "bonusBouncesRemaining", payload.bounces.bonus,
        "bounceRange", payload.bounceRange,
        "bounceChancePct", payload.bounceChancePct,
        "bounceRollPct", payload.bounceRollPct,
        "bounceDamageReductionPerBouncePct", payload.bounceDamageReductionPerBouncePct,
        "bounceDamageReductionPct", payload.bounceDamageReductionPct,
        "visualEffectId", payload.visualEffectId,
        "operationType", payload.operationType,
        "scriptedDamage", payload.scriptedDamage,
        "scriptedDamageSource", payload.scriptedDamageSource,
        "scriptedDamageAppliesModifiers", payload.scriptedDamageAppliesModifiers,
        "scriptedDamageTriggersDefenseEffects", payload.scriptedDamageTriggersDefenseEffects,
        "scriptedStunFrames", payload.scriptedStunFrames,
        "scriptedBleedStacks", payload.scriptedBleedStacks,
        "projectileClearRadiusPct", payload.projectileClearRadiusPct,
        "castSubrequestKind", payload.castSubrequestKind,
        "roleAttackEchoActType", payload.roleAttackEchoActType,
        "strengthPct", payload.strengthPct,
        "suppressNearbyTrackingProjectileProc", payload.suppressNearbyTrackingProjectileProc,
        "damageKind", payload.damageKind,
        "positionX", payload.position.x,
        "positionY", payload.position.y,
        "positionZ", payload.position.z,
        "velocityX", payload.velocity.x,
        "velocityY", payload.velocity.y,
        "velocityZ", payload.velocity.z,
        "delivery", payload.delivery.kind(),
        "payloadKind", payload.payloadClass.kind(),
        "reflectionLineage", payload.reflectionLineage,
        "potencyEffectiveAttack", payload.potencySnapshot
            ? std::optional{ payload.potencySnapshot->effectiveAttack }
            : std::nullopt,
        "potencyMagicPower", payload.potencySnapshot
            ? std::optional{ payload.potencySnapshot->magicPower }
            : std::nullopt,
        "attackForm", payload.attackForm,
        "travelOriginX", payload.travelOrigin.x,
        "travelOriginY", payload.travelOrigin.y,
        "travelOriginZ", payload.travelOrigin.z,
        "additionalHitStrengthPcts", payload.additionalHitStrengthPcts,
        "sharedMeleeSplashCount", payload.sharedMeleeSplashCount,
        "skillProjectileSpeed", payload.skillProjectileSpeed);
}

auto attackStateDigest(const Battle::BattleAttackState& state)
{
    return glz::object(
        "frame", state.frame,
        "hitRadius", state.hitRadius,
        "minimumVectorNorm", state.minimumVectorNorm,
        "nextAttackId", state.nextAttackId,
        "bounceSpawnDistance", state.bounceSpawnDistance,
        "defaultProjectileSpeed", state.defaultProjectileSpeed,
        "minimumBounceTotalFrame", state.minimumBounceTotalFrame,
        "spendNonThroughOnHit", state.spendNonThroughOnHit,
        "liveAttacks", projectSortedRange(
            state.attacks,
            [](const auto& attack) { return attack.id; },
            [](const auto& attack)
            {
                return glz::object(
                    "runtimeAttackId", attack.id,
                    "provenance", attackProvenanceDigest(attack.provenance),
                    "work", workTokenDigest(attack.castWork),
                    "payload", attackPayloadDigest(attack.state),
                    "frame", attack.frame,
                    "noHurt", attack.noHurt,
                    "contactsSuppressed", attack.contactsSuppressed,
                    "hitUnitIds", attack.hitUnitIds,
                    "invincibleBlockedUnitIds", attack.invincibleBlockedUnitIds,
                    "previousPositionX", attack.previousPosition.x,
                    "previousPositionY", attack.previousPosition.y,
                    "previousPositionZ", attack.previousPosition.z,
                    "accelerationX", attack.acceleration.x,
                    "accelerationY", attack.acceleration.y,
                    "accelerationZ", attack.acceleration.z,
                    "spiralMotion", attack.spiralMotion,
                    "spiralCenterX", attack.spiralCenter.x,
                    "spiralCenterY", attack.spiralCenter.y,
                    "spiralCenterZ", attack.spiralCenter.z,
                    "spiralRadius", attack.spiralRadius,
                    "spiralRadiusGrowth", attack.spiralRadiusGrowth,
                    "spiralAngle", attack.spiralAngle,
                    "spiralAngularVelocity", attack.spiralAngularVelocity,
                    "scheduledFinishReason", attack.scheduledFinishReason,
                    "finishReason", attack.finishReason,
                    "pendingContactTargetUnitId", attack.pendingContact
                        ? std::optional{ attack.pendingContact->targetUnitId }
                        : std::nullopt,
                    "waveContactQueue", attack.contactQueue);
            }),
        "sharedHitGroups", projectSortedRange(
            state.sharedHitGroupTargets,
            [](const auto& entry) { return entry.first; },
            [](const auto& entry)
            {
                auto targetUnitIds = entry.second;
                std::ranges::sort(targetUnitIds);
                return glz::object(
                    "sharedHitGroupId", entry.first,
                    "targetUnitIds", std::move(targetUnitIds));
            }));
}

auto queuedAttackDigest(const Battle::BattleAttackSpawnRequest& request)
{
    return glz::object(
        "provenance", attackProvenanceDigest(request.provenance),
        "work", workTokenDigest(request.castWork),
        "payload", attackPayloadDigest(request.initial),
        "initialFrame", request.initialFrame,
        "spawnDelayFrames", request.spawnDelayFrames,
        "attackerDualWieldBlockGainChancePct", request.attackerDualWieldBlockGainChancePct,
        "accelerationX", request.acceleration.x,
        "accelerationY", request.acceleration.y,
        "accelerationZ", request.acceleration.z,
        "spiralMotion", request.spiralMotion,
        "spiralCenterX", request.spiralCenter.x,
        "spiralCenterY", request.spiralCenter.y,
        "spiralCenterZ", request.spiralCenter.z,
        "spiralRadius", request.spiralRadius,
        "spiralRadiusGrowth", request.spiralRadiusGrowth,
        "spiralAngle", request.spiralAngle,
        "spiralAngularVelocity", request.spiralAngularVelocity);
}

auto effectDamageOriginDigest(const Battle::EffectDamageOrigin& origin)
{
    const auto* statusOrigin = std::get_if<Battle::EffectStatusDamageOrigin>(&origin);
    const auto* ruleOrigin = std::get_if<Battle::EffectRuleDamageOrigin>(&origin);
    return glz::object(
        "variantIndex", static_cast<std::uint64_t>(origin.index()),
        "cast", [&]() -> std::optional<decltype(castProvenanceDigest(std::declval<Battle::BattleCastProvenance>()))>
        {
            if (effectDamageAttackProvenance(origin)) return std::nullopt;
            if (const auto* cast = effectDamageCastProvenance(origin)) return castProvenanceDigest(*cast);
            return std::nullopt;
        }(),
        "attack", [&]() -> std::optional<decltype(attackProvenanceDigest(std::declval<Battle::BattleAttackProvenance>()))>
        {
            if (const auto* attack = effectDamageAttackProvenance(origin)) return attackProvenanceDigest(*attack);
            return std::nullopt;
        }(),
        "status", statusOrigin ? std::optional{ statusOrigin->contribution.kind } : std::nullopt,
        "statusSourceUnitId", statusOrigin ? statusOrigin->contribution.sourceUnitId : -1,
        "statusHolderUnitId", statusOrigin ? statusOrigin->contribution.holderUnitId : -1,
        "statusQuantity", statusOrigin ? statusOrigin->contribution.quantity : 0,
        "statusContributionSequence", statusOrigin ? statusOrigin->contribution.appliedSequence : std::uint64_t{},
        "producerRuleOrder", statusOrigin ? statusOrigin->contribution.producerRuleOrder : std::uint32_t{},
        "producerActionOrder", statusOrigin ? statusOrigin->contribution.producerActionOrder : std::uint32_t{},
        "behaviorRuleOrder", statusOrigin ? statusOrigin->contribution.behaviorRuleOrder : std::uint32_t{},
        "behaviorActionOrder", statusOrigin ? statusOrigin->behaviorActionOrder : std::uint32_t{},
        "ruleId", statusOrigin ? statusOrigin->contribution.producerRuleId.value : (ruleOrigin ? ruleOrigin->ruleId.value : std::uint64_t{}),
        "ruleActionOrder", ruleOrigin ? ruleOrigin->actionOrder : std::uint32_t{},
        "binding", statusOrigin ? std::optional{ statusOrigin->binding } : (ruleOrigin ? std::optional{ ruleOrigin->binding } : std::nullopt));
}

auto queueStateDigest(const Battle::BattleRuntimeState& state)
{
    const auto& integration = state.effectIntegration;
    return glz::object(
        "queuedAttacks", projectRange(state.nextFrame.queuedAttacks(), queuedAttackDigest),
        "queuedDamage", projectRange(state.nextFrame.queuedDamage(), [](const auto& pending)
        {
            return glz::object(
                "request", pending.request,
                "executeThresholdPct", pending.executeThresholdPct,
                "canTriggerDefenderBlock", pending.canTriggerDefenderBlock,
                "provenance", attackProvenanceDigest(pending.provenance),
                "delayedCastWork", workTokenDigest(pending.delayedCastWork),
                "effectOrigin", effectDamageOriginDigest(pending.effectOrigin),
                "effectCommandContinuationId", pending.effectCommandContinuationId);
        }),
        "effects", glz::object(
            "nextEventOrdinal", integration.nextEventOrdinal,
            "nextDamageTransactionId", integration.nextDamageTransactionId,
            "nextDamageContinuationId", integration.nextDamageContinuationId,
            "nextSharedHitGroupId", integration.nextSharedHitGroupId,
            "activeCastIds", projectRange(integration.casts, [](const auto& entry)
            {
                return entry.first.value();
            }),
            "queuedCommandBatchSizes", projectRange(
                integration.queuedCommandBatches,
                [](const auto& batch)
                {
                    return static_cast<std::uint64_t>(batch.commands.size());
                }),
            "damageContinuations", projectRange(
                integration.damageContinuations,
                [](const auto& entry)
                {
                    const auto& [continuationId, continuation] = entry;
                    return glz::object(
                        "continuationId", continuationId,
                        "remainingDamageTransactions", continuation.remainingDamageTransactions,
                        "remainingCommandCount", static_cast<std::uint64_t>(
                            continuation.commandBatch.commands.size()));
                })));
}

}  // namespace

ChessSha256 HeadlessBattleRunner::digest(const HeadlessBattleResult& result)
{
    auto units = projectSortedRange(
        result.finalRuntime.units.all(),
        [](const auto& record) { return record.core.id; },
        unitDigest);
    auto statuses = projectSortedRange(
        result.finalRuntime.units.all(),
        [](const auto& record) { return record.core.id; },
        [](const auto& record)
        {
            return statusDigest(record.core.id, record.status.effects);
        });
    const auto areas = areaDigestState(result.finalRuntime.areas);
    const auto lifecycle = castLifecycleDigest(result.finalRuntime.castLifecycle);
    const auto random = randomDigest(result.finalRuntime.random);
    const auto talentRandom = randomDigest(result.finalRuntime.talentRandom);
    std::map<int, std::optional<Battle::BattleLethalRecovery>> lethalRecoveries;
    std::map<int, Battle::BattleStrengthening> strengthening;
    std::map<int, std::optional<Battle::BattleFeignedDeath>> feignedDeaths;
    for (const auto& record : result.finalRuntime.units.all())
    {
        lethalRecoveries.emplace(record.core.id, record.damage.lethalRecovery);
        strengthening.emplace(record.core.id, record.damage.strengthening);
        feignedDeaths.emplace(record.core.id, record.damage.feignedDeath);
    }
    const auto attacks = attackStateDigest(result.finalRuntime.attacks);
    const auto queues = queueStateDigest(result.finalRuntime);
    return chessBeveSha256(
        "KYS_CHESS_BATTLE_LIFECYCLE_V1",
        talentRandom,
        lethalRecoveries,
        strengthening,
        feignedDeaths,
        result.digestEvents,
        result.summary.outcome,
        result.summary.endFrame,
        units,
        statuses,
        areas,
        lifecycle,
        random,
        attacks,
        queues,
        result.report.stats());
}

HeadlessBattleResult HeadlessBattleRunner::run(Battle::BattleRuntimeSessionCreationInput input)
{
    auto creation = Battle::BattleRuntimeSession::createInitialized(std::move(input));
    BattleReportCollector collector;
    collector.consumeInitialization(creation.initialization, creation.session);

    HeadlessBattleResult result;
    result.initialization = creation.initialization;
    Battle::BattlePresentationFrame frame;
    while (!creation.session.runtime().result.ended)
    {
        frame = creation.session.runFrame(std::move(frame));
        collector.consumeFrame(frame, creation.session);
        auto projected = Battle::battleDigestEvents(frame);
        result.digestEvents.insert(result.digestEvents.end(), projected.begin(), projected.end());
    }
    result.report = collector.report();
    result.summary = BattleSummaryBuilder::build(creation.session, result.report);
    result.finalRuntime = creation.session.runtime();
    result.digest = HeadlessBattleRunner::digest(result);
    return result;
}

}
