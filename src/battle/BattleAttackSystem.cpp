#include "BattleAttackSystem.h"
#include "BattleAttackForm.h"
#include "BattleWaveGeometry.h"

#include "../Find.h"
#include "BattleMath.h"
#include "BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <utility>
#include <vector>

namespace KysChess::Battle
{

namespace
{
bool isProjectileOperation(BattleOperationType operationType)
{
    return operationType == BattleOperationType::RangedProjectile;
}

void applyAttackPayload(BattleAttackEvent& event, const BattleAttackPayload& state)
{
    event.delivery = state.delivery;
    event.payloadClass = state.payloadClass;
    event.reflectionLineage = state.reflectionLineage;
    event.preferredTargetUnitId = state.preferredTargetUnitId;
    event.sourceUnitId = state.attackSourceUnitId;
    event.skillId = state.skillId;
    event.skillName = state.skillName;
    event.skillHurtType = state.skillHurtType;
    event.skillMagicType = state.skillMagicType;
    event.skillEffectId = state.skillEffectId;
    event.skillAttackerActProperty = state.skillAttackerActProperty;
    event.skillMagicPower = state.skillMagicPower;
    event.bounceDamageReductionPct = state.bounceDamageReductionPct;
    event.operationType = state.operationType;
    event.visualEffectId = state.visualEffectId;
    event.scriptedDamage = state.scriptedDamage;
    event.scriptedDamageSource = state.scriptedDamageSource;
    event.scriptedDamageAppliesModifiers = state.scriptedDamageAppliesModifiers;
    event.scriptedDamageTriggersDefenseEffects = state.scriptedDamageTriggersDefenseEffects;
    event.scriptedStunFrames = state.scriptedStunFrames;
    event.scriptedBleedStacks = state.scriptedBleedStacks;
    event.scriptedBleedProducer = state.scriptedBleedProducer;
    event.executeCanHitInvincible = state.executeContact.allows(event.provenance.mainProjectile);
    event.track = state.track;
    event.through = state.through;
    event.strengthPct = state.strengthPct;
    event.attackForm = state.attackForm;
    event.additionalHitStrengthPcts = state.additionalHitStrengthPcts;
    event.sharedMeleeSplashCount = state.sharedMeleeSplashCount;
    event.suppressNearbyTrackingProjectileProc = state.suppressNearbyTrackingProjectileProc;
    event.castSubrequestKind = state.castSubrequestKind;
    event.roleAttackEchoActType = state.roleAttackEchoActType;
    event.damageKind = state.damageKind;
    event.potencySnapshot = state.potencySnapshot;
    event.position = state.position;
    event.velocity = state.velocity;
    event.totalFrame = state.totalFrame;
}

void applyAttackInstance(BattleAttackEvent& event, const BattleAttackInstance& attack)
{
    assert(attack.provenance.valid());
    event.provenance = attack.provenance;
    applyAttackPayload(event, attack.state);
}

bool canResolveContactFromDefeatedSource(const BattleAttackPayload& attack)
{
    return isProjectileOperation(attack.operationType);
}

}  // namespace

BattleAttackEvent BattleAttackState::makeAttackEvent(
    BattleAttackEventType type,
    const BattleAttackInstance& attack,
    int unitId) const
{
    BattleAttackEvent event;
    event.type = type;
    event.attackId = attack.id;
    event.unitId = unitId;
    applyAttackInstance(event, attack);
    event.travelDecayPct = tagConfig.travelDecayPct(event.attackForm);
    event.frame = attack.frame;
    if (type == BattleAttackEventType::Hit)
    {
        event.trackingProjectileSpeed = attack.state.derivedProjectileSpeed();
    }
    return event;
}

BattleAttackEvent BattleAttackState::makeHitEvent(
    const BattleAttackInstance& attack,
    const BattleRuntimeUnit& target) const
{
    auto event = makeAttackEvent(BattleAttackEventType::Hit, attack, target.id);
    if (isBattleWave(attack.state.attackForm))
    {
        event.position = target.motion.position;
    }
    if (attack.state.attackForm == BattleAttackForm::Chain && attack.hitUnitIds.empty()
        && attack.provenance.cast.ultimate && attack.provenance.mainProjectile
        && attack.state.reflectionLineage == BattleAttackReflectionLineageKind::Ordinary)
    {
        // Boost only the first contact event's potency; subsequent bounces use the projectile's original potency and per-bounce decay.
        event.strengthPct = event.strengthPct * tagConfig.chain.ultimateOpeningStrengthPct / 100;
    }
    return event;
}

std::optional<BattleAttackEvent> BattleAttackState::dequeueNextContact(
    BattleAttackInstance& attack,
    const BattleRuntimeUnits& units)
{
    while (!attack.contactQueue.empty())
    {
        const int id = attack.contactQueue.front();
        attack.contactQueue.erase(attack.contactQueue.begin());
        const auto& nextTarget = units.requireCore(id);
        if (!canHit(units, attack, nextTarget))
        {
            continue;
        }
        auto hit = makeHitEvent(attack, nextTarget);
        markHit(attack, id);
        attack.pendingContact = BattlePendingAttackContact{ id };
        return hit;
    }
    return std::nullopt;
}

double BattleAttackPayload::derivedProjectileSpeed() const
{
    if (skillProjectileSpeed) return *skillProjectileSpeed;
    return Point_<double>{velocity.x, velocity.y, velocity.z}.norm();
}

std::int64_t BattleAttackEvent::hitPotencyBasisPoints() const
{
    const int bounceStrengthPct = 100 - bounceDamageReductionPct;
    if (isScriptedImpact()) return 100 * bounceStrengthPct;
    return battleTravelStrength(static_cast<std::int64_t>(strengthPct) * bounceStrengthPct,
        travelDecayPct, frame, totalFrame);
}

void applyProjectileBouncePrime(BattleAttackSpawnRequest& request, BattleAttackBouncePrime prime)
{
    assert(request.initial.attackSourceUnitId >= 0);
    assert(request.initial.bounces.bonus >= 0);
    assert(prime.count > 0);
    assert(prime.chancePct >= 0 && prime.chancePct <= 100);
    assert(prime.rollPct >= 0 && prime.rollPct < 100);
    assert(prime.range > 0);

    request.initial.bounces.bonus += prime.count;
    request.initial.bounceChancePct = std::max(request.initial.bounceChancePct, prime.chancePct);
    request.initial.bounceRollPct = prime.rollPct;
    request.initial.bounceRange = std::max(request.initial.bounceRange, prime.range);
}

bool tryApplyProjectileBouncePrime(BattleAttackSpawnRequest& request, BattleAttackBouncePrime prime)
{
    assert(request.initial.attackSourceUnitId >= 0);
    assert(prime.count > 0);
    assert(prime.chancePct >= 0 && prime.chancePct <= 100);
    assert(prime.rollPct >= 0 && prime.rollPct < 100);
    assert(prime.range > 0);

    const auto& attack = request.initial;
    const bool eligible = (attack.delivery == BattleAttackDelivery::projectile()
            || isBattleWave(attack.attackForm))
        && attack.scriptedDamage == 0
        && (attack.track
            || attack.operationType == BattleOperationType::RangedProjectile);
    if (!eligible)
    {
        return false;
    }

    applyProjectileBouncePrime(request, prime);
    return true;
}

bool attackSpawnDelayElapsed(BattleAttackSpawnRequest& request)
{
    assert(request.provenance.valid());
    assert(request.castWork.valid());
    assert(request.castWork.castId == request.provenance.cast.castId);
    assert(request.spawnDelayFrames >= 0);
    if (request.spawnDelayFrames == 0)
    {
        return true;
    }
    --request.spawnDelayFrames;
    return false;
}

BattleAttackEvent BattleAttackState::spawn(
    BattleAttackSpawnRequest&& request,
    BattleCastLifecycle& castLifecycle)
{
    assert(request.initial.attackSourceUnitId >= 0);
    assert(request.initialFrame >= 0);
    assert(request.spawnDelayFrames == 0);
    assert(request.initial.totalFrame > 0);
    assert(request.initial.bounces.native >= 0 && request.initial.bounces.bonus >= 0);
    assert(request.initial.bounceRange >= 0);
    assert(request.initial.bounceChancePct >= 0 && request.initial.bounceChancePct <= 100);
    assert(request.initial.bounceRollPct >= 0 && request.initial.bounceRollPct < 100);
    assert(request.initial.projectileClearRadiusPct == 0
        || request.initial.projectileClearRadiusPct >= 100);
    assert(request.provenance.valid());
    assert(request.castWork.valid());
    assert(request.castWork.castId == request.provenance.cast.castId);

    BattleAttackInstance attack(std::move(request.initial));
    attack.state.travelOrigin = attack.state.position;
    attack.id = allocateAttackId();
    attack.castWork = std::exchange(request.castWork, {});
    attack.provenance = completeAttackProvenance(
        request.provenance,
        battleAttackIdFromRuntimeId(attack.id));
    request.provenance = {};
    attack.contactsSuppressed = castContactsSuppressed(
        attack.provenance.cast.castId);
    castLifecycle.transferToLiveAttack(
        attack.castWork,
        attack.provenance.attackId);
    attack.previousPosition = attack.state.position;
    attack.frame = request.initialFrame;
    attack.acceleration = request.acceleration;
    attack.spiralMotion = request.spiralMotion;
    attack.spiralCenter = request.spiralCenter;
    attack.spiralRadius = request.spiralRadius;
    attack.spiralRadiusGrowth = request.spiralRadiusGrowth;
    attack.spiralAngle = request.spiralAngle;
    attack.spiralAngularVelocity = request.spiralAngularVelocity;
    attacks.push_back(std::move(attack));
    const auto& spawned = attacks.back();

    auto event = makeAttackEvent(BattleAttackEventType::AttackSpawned, spawned, spawned.state.preferredTargetUnitId);
    event.frame = 0;
    return event;
}

std::pmr::vector<BattleAttackEvent> BattleAttackState::tick(
    const BattleRuntimeUnits& units,
    BattleCastLifecycle& castLifecycle,
    std::pmr::memory_resource* memoryResource)
{
    std::pmr::vector<BattleAttackEvent> events(memoryResource);
    tick(units, castLifecycle, events);
    return events;
}

void BattleAttackState::tick(
    const BattleRuntimeUnits& units,
    BattleCastLifecycle& castLifecycle,
    std::pmr::vector<BattleAttackEvent>& events)
{
    assert(hitRadius > 0.0);
    assert(minimumVectorNorm > 0.0);
    assert(bounceSpawnDistance > 0.0);
    assert(defaultProjectileSpeed > 0.0);
    assert(minimumBounceTotalFrame > 0);

    const size_t initialAttackCount = attacks.size();
    for (size_t i = 0; i < initialAttackCount; ++i)
    {
        auto& attack = attacks[i];
        assert(attack.id >= 0);
        assert(attack.state.totalFrame > 0);
        assert(attack.state.bounces.native >= 0 && attack.state.bounces.bonus >= 0);
        assert(attack.state.bounceRange >= 0);
        assert(attack.state.bounceChancePct >= 0 && attack.state.bounceChancePct <= 100);
        assert(attack.state.bounceRollPct >= 0 && attack.state.bounceRollPct < 100);
        assert(attack.provenance.valid());
        assert(attack.castWork.valid());
        assert(attack.provenance.attackId == battleAttackIdFromRuntimeId(attack.id));
        assert(!attack.pendingContact);

        ++attack.frame;
        moveAttack(attack);
    }

    // Resolve sweeping interception after all movement, before any unit contact.
    clearProjectilesAlongPaths(units);

    for (size_t i = 0; i < initialAttackCount; ++i)
    {
        auto& attack = attacks[i];
        events.push_back(makeAttackEvent(BattleAttackEventType::Moved, attack));

        if (attack.scheduledFinishReason == AttackFinishReason::ProjectileCleared)
        {
            events.push_back(makeAttackEvent(BattleAttackEventType::ProjectileCleared, attack));
            continue;
        }

        const bool wave = isBattleWave(attack.state.attackForm);
        const BattleRuntimeUnit* target = (!wave || attack.state.requirePreferredTarget)
            ? selectTarget(units, attack)
            : nullptr;
        const bool usePreferredOnly = attack.state.requirePreferredTarget
            || (!wave && !attack.state.through
                && attack.state.preferredTargetUnitId != OptionalPreferredTargetUnitId
                && target && target->id == attack.state.preferredTargetUnitId);
        const bool scanAllEnemies = !usePreferredOnly;
        if (!target && attack.state.requirePreferredTarget)
        {
            attack.noHurt = true;
            attack.frame = std::max(attack.state.totalFrame - 5, attack.frame);
            if (!attack.scheduledFinishReason)
            {
                attack.scheduledFinishReason = AttackFinishReason::TargetLost;
                events.push_back(makeAttackEvent(BattleAttackEventType::TargetLost, attack));
            }
        }
        if (!wave && target && attack.state.track && attack.hitUnitIds.empty())
        {
            trackTarget(attack, *target);
        }

        const Pointf contactOrigin = wave ? attack.state.travelOrigin : attack.previousPosition;
        struct Candidate
        {
            int id;
            std::uint64_t distSq;
        };
        std::vector<Candidate> hitCandidates;
        const auto inspectCandidate = [&](const BattleRuntimeUnit& unit) {
            if (!wave && contactBlockedByInvincible(units, attack, unit))
            {
                markInvincibleBlocked(attack, unit.id);
                events.push_back(makeAttackEvent(BattleAttackEventType::BlockedByInvincible, attack, unit.id));
            }
            else if (canHit(units, attack, unit))
            {
                hitCandidates.push_back({
                    unit.id,
                    battleDistanceSquared2d(unit.motion.position, contactOrigin),
                });
            }
        };
        if (scanAllEnemies)
        {
            for (const auto& record : units.live())
            {
                inspectCandidate(record.core);
            }
        }
        else if (target)
        {
            inspectCandidate(*target);
        }

        std::ranges::sort(hitCandidates, [](const Candidate& lhs, const Candidate& rhs) {
            return lhs.distSq < rhs.distSq || (lhs.distSq == rhs.distSq && lhs.id < rhs.id);
        });
        if (!attack.state.through && hitCandidates.size() > 1)
        {
            hitCandidates.resize(1);
        }
        for (const auto& candidate : hitCandidates)
        {
            attack.contactQueue.push_back(candidate.id);
        }
        if (auto hit = dequeueNextContact(attack, units))
        {
            events.push_back(std::move(*hit));
        }

        if (attack.frame >= attack.state.totalFrame && !attack.pendingContact)
        {
            if (!attack.scheduledFinishReason)
            {
                attack.scheduledFinishReason = AttackFinishReason::Expired;
            }
            events.push_back(makeAttackEvent(BattleAttackEventType::Expired, attack));
        }
    }

}

BattleHitSettlementResult BattleAttackState::settleHit(
    const BattleHitSettlement& settlement,
    const BattleRuntimeUnits& units,
    BattleCastLifecycle& castLifecycle)
{
    assert(settlement.attackId >= 0);
    assert(settlement.targetUnitId >= 0);
    auto& attack = requireById(attacks, settlement.attackId);
    assert(attack.pendingContact);
    assert(attack.pendingContact->targetUnitId == settlement.targetUnitId);
    assert(!attack.finishReason);

    BattleHitSettlementResult result;
    std::optional<BattleAttackInstance> spawnedBounce;
    const auto& hitTarget = units.requireCore(settlement.targetUnitId);
    if (settlement.continuation == BattleHitContinuation::Reflected)
    {
        assert(settlement.accepted);
        BattleProjectilePropertiesSnapshot snapshot(attack.state);
        snapshot.acceleration = attack.acceleration;
        snapshot.spiralMotion = attack.spiralMotion;
        snapshot.spiralCenter = attack.spiralCenter;
        snapshot.spiralRadius = attack.spiralRadius;
        snapshot.spiralRadiusGrowth = attack.spiralRadiusGrowth;
        snapshot.spiralAngle = attack.spiralAngle;
        snapshot.spiralAngularVelocity = attack.spiralAngularVelocity;
        result.reflectedProjectile = std::move(snapshot);

        attack.noHurt = true;
        attack.contactQueue.clear();
        attack.frame = std::max(attack.state.totalFrame - 15, attack.frame);
        attack.scheduledFinishReason = AttackFinishReason::ReflectedAtHit;
    }
    else
    {
        const bool bounceAttack = attack.provenance.origin == BattleAttackOriginKind::Bounce;
        if (bounceAttack && attack.state.bounces.total() == 0)
        {
            if (!attack.scheduledFinishReason)
            {
                attack.scheduledFinishReason = AttackFinishReason::ChainEnded;
            }
            result.events.push_back(makeAttackEvent(
                BattleAttackEventType::ChainEnded,
                attack,
                hitTarget.id));
        }
        else if (attack.state.bounces.total() > 0)
        {
            const bool wave = isBattleWave(attack.state.attackForm);
            auto bounceSource = attack;
            const auto* nextTarget = attack.state.bounceChancePct > 0
                && attack.state.bounceRollPct < attack.state.bounceChancePct
                ? selectBounceTarget(units, attack, hitTarget)
                : nullptr;
            attack.state.bounces = {};
            if (!wave)
            {
                attack.noHurt = true;
                attack.contactQueue.clear();
                attack.frame = std::max(attack.state.totalFrame - 15, attack.frame);
            }
            if (nextTarget)
            {
                const int bounceAttackId = allocateAttackId();
                auto bounce = makeBounceAttack(
                    bounceSource,
                    hitTarget,
                    *nextTarget,
                    bounceAttackId,
                    castLifecycle);
                auto event = makeAttackEvent(
                    BattleAttackEventType::Bounce,
                    attack,
                    nextTarget->id);
                event.otherAttackId = bounceAttackId;
                event.otherProvenance = bounce.provenance;
                result.events.push_back(std::move(event));
                if (!wave && !attack.scheduledFinishReason)
                {
                    attack.scheduledFinishReason = AttackFinishReason::SpentOnHit;
                }
                spawnedBounce = std::move(bounce);
            }
            else if (!wave)
            {
                if (!attack.scheduledFinishReason)
                {
                    attack.scheduledFinishReason = AttackFinishReason::NoBounceTarget;
                }
                result.events.push_back(makeAttackEvent(
                    BattleAttackEventType::ChainNoTargetInRange,
                    attack,
                    hitTarget.id));
            }
        }

        if (spendNonThroughOnHit && !attack.state.through)
        {
            attack.noHurt = true;
            attack.contactQueue.clear();
            attack.frame = std::max(attack.state.totalFrame - 15, attack.frame);
            if (!attack.scheduledFinishReason)
            {
                attack.scheduledFinishReason = AttackFinishReason::SpentOnHit;
            }
        }
    }

    attack.pendingContact.reset();
    if (auto nextHit = dequeueNextContact(attack, units))
    {
        result.events.push_back(std::move(*nextHit));
    }
    else if (attack.frame >= attack.state.totalFrame)
    {
        if (!attack.scheduledFinishReason)
        {
            attack.scheduledFinishReason = AttackFinishReason::Expired;
        }
        result.events.push_back(makeAttackEvent(
            BattleAttackEventType::Expired,
            attack));
    }
    if (spawnedBounce)
    {
        attacks.push_back(std::move(*spawnedBounce));
    }
    return result;
}

void BattleAttackState::clearProjectilesAlongPaths(const BattleRuntimeUnits& units)
{
    std::set<size_t> cleared;
    for (const auto& sweep : attacks)
    {
        if (sweep.noHurt || sweep.state.projectileClearRadiusPct == 0
            || sweep.state.delivery != BattleAttackDelivery::projectile())
        {
            continue;
        }
        const int team = units.requireCore(sweep.state.attackSourceUnitId).team;
        const double radius = hitRadius * sweep.state.projectileClearRadiusPct / 100.0;
        for (size_t i = 0; i < attacks.size(); ++i)
        {
            const auto& target = attacks[i];
            if (target.noHurt || target.state.delivery != BattleAttackDelivery::projectile()
                || units.requireCore(target.state.attackSourceUnitId).team == team)
            {
                continue;
            }
            if (battleSegmentsWithinRadius(
                    sweep.previousPosition, sweep.state.position,
                    target.previousPosition, target.state.position, radius, true))
            {
                cleared.insert(i);
            }
        }
    }
    // Collect intercepted projectiles first so sweeps on both sides are independent of spawn order.
    for (const size_t i : cleared)
    {
        auto& target = attacks[i];
        target.noHurt = true;
        target.frame = target.state.totalFrame;
        target.scheduledFinishReason = AttackFinishReason::ProjectileCleared;
    }
}

bool BattleAttackState::contactsSuppressed(int attackId) const
{
    assert(attackId >= 0);
    return requireById(attacks, attackId).contactsSuppressed;
}

void BattleAttackState::suppressContacts(int attackId)
{
    assert(attackId >= 0);
    requireById(attacks, attackId).contactsSuppressed = true;

    // Existing continuation descendants must inherit suppression even when
    // the originating attack is suppressed after an earlier settlement.
    // makeBounceAttack() carries the state to any later descendants.
    bool changed;
    do
    {
        changed = false;
        for (auto& attack : attacks)
        {
            if (attack.contactsSuppressed || !attack.provenance.parentAttackId)
            {
                continue;
            }
            const auto parent = std::ranges::find_if(
                attacks,
                [&attack](const BattleAttackInstance& candidate)
                {
                    return candidate.provenance.attackId
                        == *attack.provenance.parentAttackId;
                });
            if (parent != attacks.end() && parent->contactsSuppressed)
            {
                attack.contactsSuppressed = true;
                changed = true;
            }
        }
    } while (changed);
}

bool BattleAttackState::castContactsSuppressed(BattleCastId castId) const
{
    assert(castId.valid());
    return suppressedContactCastIds.contains(castId);
}

void BattleAttackState::suppressContactsForCast(BattleCastId castId)
{
    assert(castId.valid());
    suppressedContactCastIds.insert(castId);
    for (auto& attack : attacks)
    {
        if (attack.provenance.cast.castId == castId)
        {
            attack.contactsSuppressed = true;
        }
    }
}

void BattleAttackState::releaseCastContactSuppression(BattleCastId castId)
{
    assert(castId.valid());
    suppressedContactCastIds.erase(castId);
}

void BattleAttackState::clearCastContactSuppressions()
{
    suppressedContactCastIds.clear();
}

void BattleAttackState::completeFinished(BattleCastLifecycle& castLifecycle)
{
    for (auto& attack : attacks)
    {
        if (attack.frame < attack.state.totalFrame)
        {
            continue;
        }
        assert(attack.scheduledFinishReason);
        finishAttack(attack, *attack.scheduledFinishReason, castLifecycle);
    }
}

void BattleAttackState::eraseFinished()
{
    attacks.erase(
        std::remove_if(
            attacks.begin(),
            attacks.end(),
            [](const BattleAttackInstance& attack)
            {
                if (attack.frame < attack.state.totalFrame)
                {
                    assert(attack.provenance.valid());
                    assert(attack.castWork.valid());
                    return false;
                }
                assert(attack.provenance.valid());
                assert(attack.finishReason);
                assert(!attack.castWork.valid());
                return true;
            }),
        attacks.end());
}

void BattleAttackState::pruneFinished(BattleCastLifecycle& castLifecycle)
{
    completeFinished(castLifecycle);
    eraseFinished();
}

void BattleAttackState::cancelAllForBattleEnd(BattleCastLifecycle& castLifecycle)
{
    for (auto& attack : attacks)
    {
        if (attack.finishReason)
        {
            assert(!attack.castWork.valid());
            continue;
        }
        finishAttack(attack, AttackFinishReason::BattleEnded, castLifecycle);
    }
    attacks.clear();
    sharedHitGroupTargets.clear();
}

int BattleAttackState::allocateAttackId()
{
    assert(nextAttackId >= 0);
    if (nextAttackId == 0 && !attacks.empty())
    {
        auto maxId = attacks.front().id;
        for (const auto& attack : attacks)
        {
            assert(attack.id >= 0);
            maxId = std::max(maxId, attack.id);
        }
        nextAttackId = maxId + 1;
    }
    return nextAttackId++;
}

const BattleRuntimeUnit* BattleAttackState::selectTarget(
    const BattleRuntimeUnits& units,
    const BattleAttackInstance& attack) const
{
    const auto& attacker = units.requireCore(attack.state.attackSourceUnitId);
    if (!attacker.alive && !canResolveContactFromDefeatedSource(attack.state))
    {
        return nullptr;
    }

    const auto alreadyHandled = [&](int unitId) {
        return hasHitUnit(attack, unitId)
            || hasSharedHit(attack.provenance.sharedHitGroupId, unitId)
            || hasInvincibleBlockedUnit(attack, unitId);
    };
    const bool skipHandled = attack.state.through && !attack.state.requirePreferredTarget;

    if (attack.state.preferredTargetUnitId != OptionalPreferredTargetUnitId)
    {
        assert(attack.state.preferredTargetUnitId >= 0);
        const auto& preferred = units.requireCore(attack.state.preferredTargetUnitId);
        if (preferred.alive && preferred.team != attacker.team
            && (!skipHandled || !alreadyHandled(preferred.id)))
        {
            return &preferred;
        }
        if (attack.state.requirePreferredTarget)
        {
            return nullptr;
        }
    }

    const BattleRuntimeUnit* best = nullptr;
    std::uint64_t bestDistanceSquared{};
    for (const auto& unitRecord : units.live())
    {
        const auto& unit = unitRecord.core;
        if (unit.team == attacker.team)
        {
            continue;
        }
        if (skipHandled && alreadyHandled(unit.id))
        {
            continue;
        }
        const std::uint64_t candidateDistanceSquared = battleDistanceSquared2d(
            unit.motion.position,
            attack.state.position);
        if (!best
            || candidateDistanceSquared < bestDistanceSquared
            || (candidateDistanceSquared == bestDistanceSquared && unit.id < best->id))
        {
            best = &unit;
            bestDistanceSquared = candidateDistanceSquared;
        }
    }
    return best;
}

bool BattleAttackState::hasHitUnit(const BattleAttackInstance& attack, int unitId) const
{
    return std::find(attack.hitUnitIds.begin(), attack.hitUnitIds.end(), unitId) != attack.hitUnitIds.end();
}

bool BattleAttackState::hasInvincibleBlockedUnit(const BattleAttackInstance& attack, int unitId) const
{
    return std::find(
        attack.invincibleBlockedUnitIds.begin(),
        attack.invincibleBlockedUnitIds.end(),
        unitId) != attack.invincibleBlockedUnitIds.end();
}

bool BattleAttackState::hasSharedHit(
    int sharedHitGroupId,
    int unitId) const
{
    if (sharedHitGroupId <= 0)
    {
        return false;
    }
    auto it = sharedHitGroupTargets.find(sharedHitGroupId);
    if (it == sharedHitGroupTargets.end())
    {
        return false;
    }
    return std::find(it->second.begin(), it->second.end(), unitId) != it->second.end();
}

void BattleAttackState::markHit(BattleAttackInstance& attack, int unitId)
{
    assert(unitId >= 0);
    assert(!hasHitUnit(attack, unitId));
    attack.hitUnitIds.push_back(unitId);
    const auto sharedHitGroupId = attack.provenance.sharedHitGroupId;
    if (sharedHitGroupId > 0)
    {
        auto& sharedHits = sharedHitGroupTargets[sharedHitGroupId];
        assert(std::find(sharedHits.begin(), sharedHits.end(), unitId) == sharedHits.end());
        sharedHits.push_back(unitId);
    }
}

void BattleAttackState::markInvincibleBlocked(BattleAttackInstance& attack, int unitId) const
{
    assert(unitId >= 0);
    assert(!hasInvincibleBlockedUnit(attack, unitId));
    attack.invincibleBlockedUnitIds.push_back(unitId);
}

void BattleAttackState::moveAttack(BattleAttackInstance& attack) const
{
    const Pointf positionBeforeMove = attack.state.position;
    if (attack.spiralMotion)
    {
        attack.spiralRadius += attack.spiralRadiusGrowth;
        attack.spiralAngle += attack.spiralAngularVelocity;
        const auto [sine, cosine] = deterministicSinCos(attack.spiralAngle);
        attack.state.position = attack.spiralCenter + Pointf{
            static_cast<float>(cosine * attack.spiralRadius),
            static_cast<float>(sine * attack.spiralRadius),
            0.0f,
        };
        attack.state.velocity = {
            static_cast<float>(cosine * attack.spiralRadiusGrowth),
            static_cast<float>(sine * attack.spiralRadiusGrowth),
            0.0f,
        };
        attack.previousPosition = positionBeforeMove;
        return;
    }

    attack.state.velocity += attack.acceleration;
    attack.state.position += attack.state.velocity;
    attack.previousPosition = positionBeforeMove;
    if (attack.frame == 1
        && !isBattleWave(attack.state.attackForm)
        && attack.state.preferredTargetUnitId >= 0
        && isProjectileOperation(attack.state.operationType))
    {
        attack.previousPosition = positionBeforeMove - attack.state.velocity;
    }
}

void BattleAttackState::trackTarget(
    BattleAttackInstance& attack,
    const BattleRuntimeUnit& target) const
{
    const double speed = attack.state.velocity.norm();
    if (speed <= minimumVectorNorm)
    {
        return;
    }
    auto correction = normalizedTo(target.motion.position - attack.state.position, speed / 20.0, minimumVectorNorm);
    attack.state.velocity += correction;
    attack.state.velocity = normalizedTo(attack.state.velocity, speed, minimumVectorNorm);
}

bool BattleAttackState::canContactTarget(
    const BattleRuntimeUnits& units,
    const BattleAttackInstance& attack,
    const BattleRuntimeUnit& target) const
{
    if (attack.noHurt
        || !target.alive
        || hasHitUnit(attack, target.id)
        || hasSharedHit(attack.provenance.sharedHitGroupId, target.id))
    {
        return false;
    }

    const auto& attacker = units.requireCore(attack.state.attackSourceUnitId);
    if ((!attacker.alive && !canResolveContactFromDefeatedSource(attack.state)) || attacker.team == target.team)
    {
        return false;
    }

    if (isBattleWave(attack.state.attackForm))
    {
        const float previousRadius = (attack.previousPosition - attack.state.travelOrigin).norm();
        const float radius = (attack.state.position - attack.state.travelOrigin).norm();
        return battleWaveContacts(attack.state.attackForm, attack.state.travelOrigin, attack.state.velocity,
            previousRadius, radius, static_cast<float>(waveTargetRadius), target.motion.position, tagConfig.fan.slope);
    }
    return battlePointSegmentWithinRadius(
        target.motion.position,
        attack.previousPosition,
        attack.state.position,
        hitRadius);
}

bool BattleAttackState::contactBlockedByInvincible(
    const BattleRuntimeUnits& units,
    const BattleAttackInstance& attack,
    const BattleRuntimeUnit& target) const
{
    return target.invincible > 0
        && !attack.state.executeContact.allows(attack.provenance.mainProjectile)
        && !hasInvincibleBlockedUnit(attack, target.id)
        && canContactTarget(units, attack, target);
}

bool BattleAttackState::canHit(
    const BattleRuntimeUnits& units,
    const BattleAttackInstance& attack,
    const BattleRuntimeUnit& target) const
{
    if (target.invincible > 0 && !attack.state.executeContact.allows(attack.provenance.mainProjectile))
    {
        return false;
    }

    return canContactTarget(units, attack, target);
}

const BattleRuntimeUnit* BattleAttackState::selectBounceTarget(
    const BattleRuntimeUnits& units,
    const BattleAttackInstance& attack,
    const BattleRuntimeUnit& hitTarget) const
{
    assert(attack.state.bounces.total() > 0);
    assert(attack.state.bounceRange > 0);

    const auto& attacker = units.requireCore(attack.state.attackSourceUnitId);

    const BattleRuntimeUnit* best = nullptr;
    const std::uint64_t maximumDistanceSquared = battleDistanceSquared2d(
        {},
        {static_cast<float>(attack.state.bounceRange), 0.0f, 0.0f});
    std::uint64_t bestDistanceSquared = maximumDistanceSquared;
    for (const auto& unitRecord : units.live())
    {
        const auto& unit = unitRecord.core;
        if (unit.team == attacker.team
            || unit.id == hitTarget.id
            || hasHitUnit(attack, unit.id)
            || hasSharedHit(attack.provenance.sharedHitGroupId, unit.id))
        {
            continue;
        }

        const std::uint64_t candidateDistanceSquared = battleDistanceSquared2d(
            hitTarget.motion.position,
            unit.motion.position);
        if (candidateDistanceSquared > maximumDistanceSquared)
        {
            continue;
        }
        if (!best
            || candidateDistanceSquared < bestDistanceSquared
            || (candidateDistanceSquared == bestDistanceSquared && unit.id < best->id))
        {
            best = &unit;
            bestDistanceSquared = candidateDistanceSquared;
        }
    }
    return best;
}

BattleAttackInstance BattleAttackState::makeBounceAttack(
    const BattleAttackInstance& source,
    const BattleRuntimeUnit& hitTarget,
    const BattleRuntimeUnit& nextTarget,
    int attackId,
    BattleCastLifecycle& castLifecycle) const
{
    assert(attackId >= 0);
    assert(source.state.bounces.total() > 0);

    auto bounce = source;
    assert(source.state.bounceDamageReductionPerBouncePct >= 0
        && source.state.bounceDamageReductionPerBouncePct <= 100);
    bounce.id = attackId;
    bounce.provenance = {};
    bounce.castWork = {};
    bounce.scheduledFinishReason.reset();
    bounce.finishReason.reset();
    bounce.pendingContact.reset();
    assert(source.provenance.valid());
    assert(source.castWork.valid());
    // Consume the skill's native chain bounces first; effect-granted bounces count as secondary hits.
    const bool nativeBounce = bounce.state.bounces.native > 0;
    if (nativeBounce)
        --bounce.state.bounces.native;
    else
        --bounce.state.bounces.bonus;
    BattleAttackReservationRequest request;
    request.parentAttackId = source.provenance.attackId;
    request.origin = BattleAttackOriginKind::Bounce;
    request.mainProjectile = nativeBounce && source.provenance.mainProjectile;
    request.sharedHitGroupId = source.provenance.sharedHitGroupId;
    request.propagation = source.provenance.propagation
            == CastPropagationPolicy::SourceRules
        ? CastPropagationPolicy::SourceHitRulesOnly
        : source.provenance.propagation;
    const auto reservation = castLifecycle.reserveAttack(
        source.provenance.cast.castId,
        request);
    bounce.provenance = completeAttackProvenance(
        reservation.provenance,
        battleAttackIdFromRuntimeId(attackId));
    bounce.castWork = reservation.work;
    castLifecycle.transferToLiveAttack(
        reservation.work,
        bounce.provenance.attackId);
    bounce.state.preferredTargetUnitId = nextTarget.id;
    bounce.state.requirePreferredTarget = true;
    bounce.state.track = false;
    bounce.state.through = false;
    bounce.noHurt = false;
    bounce.contactsSuppressed = source.contactsSuppressed;
    bounce.frame = 0;
    // Accumulate percentage points against base damage (100%, 75%, 50%), rather than compounding per bounce.
    bounce.state.bounceDamageReductionPct = std::min(100,
        source.state.bounceDamageReductionPct + source.state.bounceDamageReductionPerBouncePct);

    // Bounces travel as two-frame chain segments; target selection, reflection, hit provenance, and bonus damage still go through standard resolution.
    bounce.contactQueue.clear();
    bounce.state.delivery = BattleAttackDelivery::projectile();
    bounce.state.attackForm = BattleAttackForm::Chain;
    bounce.state.skillProjectileSpeed.reset();
    bounce.state.travelOrigin = hitTarget.motion.position;
    bounce.state.position = hitTarget.motion.position;
    bounce.previousPosition = bounce.state.position;
    bounce.state.velocity = (nextTarget.motion.position - bounce.state.position) * .5f;
    bounce.state.totalFrame = 2;
    return bounce;
}

void BattleAttackState::finishAttack(
    BattleAttackInstance& attack,
    AttackFinishReason reason,
    BattleCastLifecycle& castLifecycle)
{
    assert(attack.id >= 0);
    assert(attack.provenance.valid());
    assert(attack.provenance.attackId == battleAttackIdFromRuntimeId(attack.id));
    assert(attack.castWork.valid());
    assert(attack.castWork.castId == attack.provenance.cast.castId);
    assert(!attack.finishReason);

    attack.finishReason = reason;
    castLifecycle.completeWork(
        attack.castWork,
        CastWorkResult::attackFinished(reason));
    attack.castWork = {};
}

}  // namespace KysChess::Battle
