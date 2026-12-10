#include "HeadlessBattleRunner.h"
#include "ChessGameContent.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <tuple>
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

// Each projection returns a value-only std::tuple matching the exact V1 untagged BEVE field order and types.
auto randomDigest(const auto& random)
{
    return std::tuple(
        random.seed(),
        random.rawDrawCount());
}

auto unitDigest(const Battle::BattleRuntimeUnitRecord& record)
{
    const auto& unit = record.core;
    return std::tuple(
        unit.id,
        unit.realRoleId,
        unit.team,
        unit.alive,
        unit.feignedDeathFrames,
        unit.vitals,
        unit.shield,
        unit.invincible,
        unit.stats,
        unit.star,
        unit.chessInstanceId,
        record.meleeGuard);
}

auto statusDigest(int unitId, const Battle::BattleStatusEffectState& status)
{
    return std::tuple(
        unitId,
        status.freezeReductionPct,
        status.shieldFreezeResPct,
        status.controlImmunityFrames,
        status.statusShield,
        status.staggerShield,
        status.nextStatusSequence,
        projectRange(status.statuses, [](const auto& contribution)
        {
            return std::tuple(
                contribution.kind,
                contribution.producer,
                contribution.producerFamily,
                contribution.familyLocalLimit,
                contribution.behavior
                    ? std::optional{ statusBehaviorContentFingerprint(*contribution.behavior) }
                    : std::nullopt,
                contribution.behaviorRuntime,
                contribution.sourceUnitId,
                contribution.remainingFrames,
                contribution.maximumFrames,
                contribution.stacks,
                contribution.origin,
                contribution.appliedSequence);
        }));
}

auto areaDigestState(const Battle::BattleAreaEffectState& state)
{
    return std::tuple(
        state.nextAreaId,
        projectSortedRange(
            state.areas,
            [](const auto& area) { return area.id.value; },
            [](const auto& area)
            {
                return std::tuple(
                    area.id.value,
                    area.source,
                    area.sourceTeam,
                    area.geometry,
                    area.anchor.kind,
                    area.anchor.fixedPosition.x,
                    area.anchor.fixedPosition.y,
                    area.anchor.fixedPosition.z,
                    area.anchor.sourceUnitId,
                    area.createdFrame,
                    area.expiresFrameExclusive,
                    area.sourceDeath,
                    area.mergeKey,
                    area.merge,
                    area.modifiers);
            }));
}

auto castProvenanceDigest(const Battle::BattleCastProvenance& provenance)
{
    return std::tuple(
        provenance.rootCastId.value(),
        provenance.castId.value(),
        provenance.parentCastId
            ? std::optional{ provenance.parentCastId->value() }
            : std::nullopt,
        provenance.sourceUnitId,
        provenance.magicId,
        provenance.ultimate,
        provenance.origin,
        provenance.propagation);
}

auto workTokenDigest(const Battle::CastWorkToken& token)
{
    return std::tuple(
        token.id.value(),
        token.castId.value());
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
    return std::tuple(
        castProvenanceDigest(cast),
        effectivePropagation,
        origin,
        attackId,
        parentAttackId,
        attackOrdinal,
        rootAttack,
        mainProjectile,
        sharedHitGroupId,
        hitPotencyBasisPoints);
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
    return std::tuple(
        std::vector<int>(
            aggregate.distinctHitUnitIds.begin(),
            aggregate.distinctHitUnitIds.end()),
        aggregate.highestActualHpDamage,
        aggregate.totalActualHpDamage,
        projectRange(aggregate.attacksByOrdinal, [](const auto& entry)
        {
            const auto& [ordinal, attack] = entry;
            assert(ordinal == attack.attackOrdinal);
            return std::tuple(
                attack.attackId.value(),
                attack.attackOrdinal,
                std::vector<int>(
                    attack.hitUnitIds.begin(),
                    attack.hitUnitIds.end()),
                attack.highestActualHpDamage,
                attack.totalActualHpDamage,
                attack.finishReason);
        }));
}

auto castRuntimeDigest(const Battle::BattleCastRuntime& runtime)
{
    return std::tuple(
        castProvenanceDigest(runtime.provenance),
        runtime.outstandingWork,
        castAggregateDigest(runtime.aggregate),
        runtime.cancelledBeforeCommit,
        runtime.grantedMeleeGuard,
        runtime.continuationDispatched,
        runtime.settlementQueued,
        runtime.settledDispatched,
        runtime.continuationFrame,
        runtime.settledFrame,
        runtime.cancelledFrame,
        runtime.terminalReason);
}

auto castLifecycleDigest(const Battle::BattleCastLifecycle& lifecycle)
{
    const auto snapshot = lifecycle.snapshot();
    return std::tuple(
        snapshot.terminalState,
        snapshot.battleEndedFrame,
        snapshot.nextCastId,
        snapshot.nextWorkId,
        projectRange(snapshot.activeCasts, [](const auto& cast)
        {
            return std::tuple(
                castRuntimeDigest(cast.runtime),
                cast.nextAttackOrdinal,
                cast.rootAttackReserved,
                cast.parentChildWork
                    ? std::optional{ workTokenDigest(*cast.parentChildWork) }
                    : std::nullopt,
                cast.continuationWindowOpen);
        }),
        projectRange(snapshot.retiredCasts, castRuntimeDigest),
        projectRange(snapshot.work, [](const auto& work)
        {
            return std::tuple(
                workTokenDigest(work.token),
                work.kind,
                work.attackId
                    ? std::optional{ work.attackId->value() }
                    : std::nullopt,
                work.attackOrdinal);
        }));
}

auto attackPayloadDigest(const Battle::BattleAttackPayload& payload)
{
    return std::tuple(
        payload.attackSourceUnitId,
        payload.skillId,
        payload.skillName,
        payload.skillHurtType,
        payload.skillMagicType,
        payload.skillEffectId,
        payload.skillAttackerActProperty,
        payload.skillMagicPower,
        payload.preferredTargetUnitId,
        payload.requirePreferredTarget,
        payload.totalFrame,
        payload.track,
        payload.through,
        payload.executeContact.mainHit,
        payload.executeContact.secondaryHit,
        payload.bounces.native,
        payload.bounces.bonus,
        payload.bounceRange,
        payload.bounceChancePct,
        payload.bounceRollPct,
        payload.bounceDamageReductionPerBouncePct,
        payload.bounceDamageReductionPct,
        payload.visualEffectId,
        payload.operationType,
        payload.scriptedDamage,
        payload.scriptedDamageSource,
        payload.scriptedDamageAppliesModifiers,
        payload.scriptedDamageTriggersDefenseEffects,
        payload.scriptedStunFrames,
        payload.scriptedBleedStacks,
        payload.projectileClearRadiusPct,
        payload.castSubrequestKind,
        payload.roleAttackEchoActType,
        payload.strengthPct,
        payload.suppressNearbyTrackingProjectileProc,
        payload.damageKind,
        payload.position.x,
        payload.position.y,
        payload.position.z,
        payload.velocity.x,
        payload.velocity.y,
        payload.velocity.z,
        payload.delivery.kind(),
        payload.payloadClass.kind(),
        payload.reflectionLineage,
        payload.potencySnapshot
            ? std::optional{ payload.potencySnapshot->effectiveAttack }
            : std::nullopt,
        payload.potencySnapshot
            ? std::optional{ payload.potencySnapshot->magicPower }
            : std::nullopt,
        payload.attackForm,
        payload.travelOrigin.x,
        payload.travelOrigin.y,
        payload.travelOrigin.z,
        payload.additionalHitStrengthPcts,
        payload.sharedMeleeSplashCount,
        payload.skillProjectileSpeed);
}

auto attackStateDigest(const Battle::BattleAttackState& state)
{
    return std::tuple(
        state.frame,
        state.hitRadius,
        state.minimumVectorNorm,
        state.nextAttackId,
        state.bounceSpawnDistance,
        state.defaultProjectileSpeed,
        state.minimumBounceTotalFrame,
        state.spendNonThroughOnHit,
        projectSortedRange(
            state.attacks,
            [](const auto& attack) { return attack.id; },
            [](const auto& attack)
            {
                return std::tuple(
                    attack.id,
                    attackProvenanceDigest(attack.provenance),
                    workTokenDigest(attack.castWork),
                    attackPayloadDigest(attack.state),
                    attack.frame,
                    attack.noHurt,
                    attack.contactsSuppressed,
                    attack.hitUnitIds,
                    attack.invincibleBlockedUnitIds,
                    attack.previousPosition.x,
                    attack.previousPosition.y,
                    attack.previousPosition.z,
                    attack.acceleration.x,
                    attack.acceleration.y,
                    attack.acceleration.z,
                    attack.spiralMotion,
                    attack.spiralCenter.x,
                    attack.spiralCenter.y,
                    attack.spiralCenter.z,
                    attack.spiralRadius,
                    attack.spiralRadiusGrowth,
                    attack.spiralAngle,
                    attack.spiralAngularVelocity,
                    attack.scheduledFinishReason,
                    attack.finishReason,
                    attack.pendingContact
                        ? std::optional{ attack.pendingContact->targetUnitId }
                        : std::nullopt,
                    attack.contactQueue);
            }),
        projectSortedRange(
            state.sharedHitGroupTargets,
            [](const auto& entry) { return entry.first; },
            [](const auto& entry)
            {
                auto targetUnitIds = entry.second;
                std::ranges::sort(targetUnitIds);
                return std::tuple(
                    entry.first,
                    std::move(targetUnitIds));
            }));
}

auto queuedAttackDigest(const Battle::BattleAttackSpawnRequest& request)
{
    return std::tuple(
        attackProvenanceDigest(request.provenance),
        workTokenDigest(request.castWork),
        attackPayloadDigest(request.initial),
        request.initialFrame,
        request.spawnDelayFrames,
        request.attackerDualWieldBlockGainChancePct,
        request.acceleration.x,
        request.acceleration.y,
        request.acceleration.z,
        request.spiralMotion,
        request.spiralCenter.x,
        request.spiralCenter.y,
        request.spiralCenter.z,
        request.spiralRadius,
        request.spiralRadiusGrowth,
        request.spiralAngle,
        request.spiralAngularVelocity);
}

auto effectDamageOriginDigest(const Battle::EffectDamageOrigin& origin)
{
    const auto* statusOrigin = std::get_if<Battle::EffectStatusDamageOrigin>(&origin);
    const auto* ruleOrigin = std::get_if<Battle::EffectRuleDamageOrigin>(&origin);
    return std::tuple(
        static_cast<std::uint64_t>(origin.index()),
        [&]() -> std::optional<decltype(castProvenanceDigest(std::declval<Battle::BattleCastProvenance>()))>
        {
            if (effectDamageAttackProvenance(origin)) return std::nullopt;
            if (const auto* cast = effectDamageCastProvenance(origin)) return castProvenanceDigest(*cast);
            return std::nullopt;
        }(),
        [&]() -> std::optional<decltype(attackProvenanceDigest(std::declval<Battle::BattleAttackProvenance>()))>
        {
            if (const auto* attack = effectDamageAttackProvenance(origin)) return attackProvenanceDigest(*attack);
            return std::nullopt;
        }(),
        statusOrigin ? std::optional{ statusOrigin->contribution.kind } : std::nullopt,
        statusOrigin ? statusOrigin->contribution.sourceUnitId : -1,
        statusOrigin ? statusOrigin->contribution.holderUnitId : -1,
        statusOrigin ? statusOrigin->contribution.quantity : 0,
        statusOrigin ? statusOrigin->contribution.appliedSequence : std::uint64_t{},
        statusOrigin ? statusOrigin->contribution.producerRuleOrder : std::uint32_t{},
        statusOrigin ? statusOrigin->contribution.producerActionOrder : std::uint32_t{},
        statusOrigin ? statusOrigin->contribution.behaviorRuleOrder : std::uint32_t{},
        statusOrigin ? statusOrigin->behaviorActionOrder : std::uint32_t{},
        statusOrigin ? statusOrigin->contribution.producerRuleId.value : (ruleOrigin ? ruleOrigin->ruleId.value : std::uint64_t{}),
        ruleOrigin ? ruleOrigin->actionOrder : std::uint32_t{},
        statusOrigin ? std::optional{ statusOrigin->binding } : (ruleOrigin ? std::optional{ ruleOrigin->binding } : std::nullopt));
}

auto queueStateDigest(const Battle::BattleRuntimeState& state)
{
    const auto& integration = state.effectIntegration;
    return std::tuple(
        projectRange(state.nextFrame.queuedAttacks(), queuedAttackDigest),
        projectRange(state.nextFrame.queuedDamage(), [](const auto& pending)
        {
            return std::tuple(
                pending.request,
                pending.executeThresholdPct,
                pending.canTriggerDefenderBlock,
                attackProvenanceDigest(pending.provenance),
                workTokenDigest(pending.delayedCastWork),
                effectDamageOriginDigest(pending.effectOrigin),
                pending.effectCommandContinuationId);
        }),
        std::tuple(
            integration.nextEventOrdinal,
            integration.nextDamageTransactionId,
            integration.nextDamageContinuationId,
            integration.nextSharedHitGroupId,
            projectRange(integration.casts, [](const auto& entry)
            {
                return entry.first.value();
            }),
            projectRange(
                integration.queuedCommandBatches,
                [](const auto& batch)
                {
                    return static_cast<std::uint64_t>(batch.commands.size());
                }),
            projectRange(
                integration.damageContinuations,
                [](const auto& entry)
                {
                    const auto& [continuationId, continuation] = entry;
                    return std::tuple(
                        continuationId,
                        continuation.remainingDamageTransactions,
                        static_cast<std::uint64_t>(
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
