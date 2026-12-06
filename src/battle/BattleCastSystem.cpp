#include "BattleCastSystem.h"
#include "BattleAttackForm.h"

#include "BattleLogSegments.h"
#include "../Find.h"
#include "BattleMath.h"
#include "BattleCombatIntent.h"
#include "BattleProjectileTargetingSystem.h"
#include "BattleRuntimeRandom.h"
#include "BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <ranges>
#include <vector>

namespace KysChess::Battle
{

int battleActionCooldownFloor(const BattleCastConfig& config, BattleOperationType operationType)
{
    const int operationIndex = battleOperationIndex(operationType);
    assert(config.castFrames[operationIndex] > 0);
    assert(config.castFrameJitterRadius >= 0);
    assert(config.minimumCooldownAfterCastPadding >= 0);
    return config.castFrames[operationIndex]
        + config.castFrameJitterRadius
        + config.minimumCooldownAfterCastPadding;
}

int battleActionCooldownFrames(const BattleCastConfig& config, BattleOperationType operationType,
    int effectiveSpeed, int proficiency, int attackSpeedPct)
{
    const int floorFrames = battleActionCooldownFloor(config, operationType);
    assert(config.minimumAttackSpeedFactorPct > 0);
    assert(config.maximumAttackSpeedFactorPct >= config.minimumAttackSpeedFactorPct);
    const std::int64_t factor = std::clamp<std::int64_t>(
        std::int64_t{ 100 } + static_cast<std::int64_t>(attackSpeedPct),
        config.minimumAttackSpeedFactorPct,
        config.maximumAttackSpeedFactorPct);
    if (operationType == BattleOperationType::Dash)
    {
        assert(config.dashBaseCooldownFrames > 0);
        const std::int64_t numerator = static_cast<std::int64_t>(config.dashBaseCooldownFrames) * 100;
        if (factor >= numerator)
        {
            return floorFrames;
        }
        const std::int64_t frames = (numerator + factor / 2) / factor;
        return static_cast<int>(std::max<std::int64_t>(floorFrames, frames));
    }
    const std::int64_t baseRate = operationType == BattleOperationType::Melee
        ? config.meleeBaseAttackRateMilli
        : config.nonMeleeBaseAttackRateMilli;
    assert(baseRate > 0);
    assert(config.attackRateMilliPerStat >= 0);
    const std::int64_t clampedSpeed = std::max<std::int64_t>(0, effectiveSpeed);
    const std::int64_t clampedProficiency = std::max<std::int64_t>(0, proficiency);
    constexpr std::int64_t kNumerator = 6'000'000;
    if (factor >= kNumerator || clampedSpeed >= kNumerator || clampedProficiency >= kNumerator)
    {
        return floorFrames;
    }
    const std::int64_t rate = baseRate
        + static_cast<std::int64_t>(config.attackRateMilliPerStat) * (clampedSpeed + clampedProficiency);
    if (rate >= kNumerator)
    {
        return floorFrames;
    }
    const std::int64_t denom = rate * factor;
    const std::int64_t frames = (kNumerator + denom / 2) / denom;
    return static_cast<int>(std::max<std::int64_t>(floorFrames, frames));
}

double battleEffectiveAttackSpeed(const BattleCastConfig& config, BattleOperationType operationType,
    int effectiveSpeed, int proficiency, int attackSpeedPct)
{
    const int interval = battleActionCooldownFrames(config, operationType, effectiveSpeed, proficiency, attackSpeedPct);
    return 60.0 / static_cast<double>(interval);
}

double battleProjectileTravelDistance(const BattleCastGeometry& geometry, int selectDistance)
{
    assert(selectDistance > 0);
    assert(geometry.projectileBaseTravel > 0.0);
    assert(geometry.projectileTravelPerSelectDistance >= 0.0);
    return geometry.projectileBaseTravel
        + (selectDistance - 1) * geometry.projectileTravelPerSelectDistance;
}

int projectileFramesForSelectDistance(const BattleCastGeometry& geometry, int selectDistance, double speed,
    double extraTravelPixels, int travelPct)
{
    assert(speed > 0.0);
    const double travel = std::max(0.0, battleProjectileTravelDistance(geometry, selectDistance) + extraTravelPixels)
        * travelPct / 100.0;
    return std::max(1, static_cast<int>(travel / speed));
}

BattleCastStart beginTrackedRootCastAttacks(
    BattleCastLifecycle& lifecycle,
    const BattleCastDecision& decision,
    std::span<BattleAttackSpawnRequest> attackSpawnRequests)
{
    assert(decision.canCast);
    assert(decision.unitId >= 0);
    assert(decision.skillId >= 0);

    const auto start = lifecycle.beginRootCast({
        decision.unitId,
        decision.skillId,
        decision.ultimate,
        decision.ultimate ? CastOriginKind::Ultimate : CastOriginKind::Normal,
        CastPropagationPolicy::SourceRules,
    });

    for (std::size_t i = 0; i < attackSpawnRequests.size(); ++i)
    {
        auto& request = attackSpawnRequests[i];
        assert(request.initial.attackSourceUnitId == decision.unitId);
        assert(request.initial.skillId == decision.skillId);
        assert(!request.provenance.valid());
        assert(!request.castWork.valid());

        BattleAttackReservationRequest reservationRequest;
        reservationRequest.parentAttackId = request.provenance.parentAttackId;
        reservationRequest.origin = request.provenance.origin;
        reservationRequest.rootAttack = i == 0;
        reservationRequest.mainProjectile = request.provenance.mainProjectile;
        reservationRequest.sharedHitGroupId = request.provenance.sharedHitGroupId;
        reservationRequest.propagation = i == 0
            ? request.provenance.propagation
            : (request.provenance.propagation == CastPropagationPolicy::SourceRules
                ? CastPropagationPolicy::SourceHitRulesOnly
                : request.provenance.propagation);
        const auto reservation = lifecycle.reserveAttack(
            start.provenance.castId,
            reservationRequest);
        request.provenance = reservation.provenance;
        request.castWork = reservation.work;
    }
    return start;
}

int advanceOperationCountAfterCommittedCast(int operationCount,
                                            bool ultimate,
                                            BattleOperationType operationType,
                                            int strengthenedMeleeOperationCountThreshold)
{
    assert(operationCount >= 0);
    assert(strengthenedMeleeOperationCountThreshold >= 0);

    if (operationType != BattleOperationType::Melee)
    {
        return operationCount;
    }
    if (ultimate || operationCount >= strengthenedMeleeOperationCountThreshold)
    {
        return 0;
    }
    return operationCount + 1;
}

namespace
{
BattleSkillState toCombatSkill(const BattleCastSkillState& skill)
{
    BattleSkillState combatSkill;
    combatSkill.id = skill.id;
    combatSkill.operation = skill.operation();
    combatSkill.magicType = skill.magicType;
    combatSkill.reach = skill.reach;
    if (combatSkill.operation != BattleOperationType::None) combatSkill.form = skill.form;
    return combatSkill;
}

Pointf castFacing(const BattleCastInput& input)
{
    auto facing = input.targetPosition - input.unit.position;
    assert(input.config.minimumFacingNorm > 0.0);
    assert(facing.norm() > input.config.minimumFacingNorm);
    return normalizedTo(facing, 1.0, input.config.minimumFacingNorm);
}

void assertCastSharedConfig(const BattleCastConfig& config)
{
    assert(config.castFrameJitterRadius >= 0);
    assert(config.minimumCooldownAfterCastPadding >= 0);
    assert(config.meleeBaseAttackRateMilli > 0);
    assert(config.nonMeleeBaseAttackRateMilli > 0);
    assert(config.attackRateMilliPerStat >= 0);
    assert(config.dashBaseCooldownFrames > 0);
    assert(config.minimumAttackSpeedFactorPct > 0);
    assert(config.maximumAttackSpeedFactorPct >= config.minimumAttackSpeedFactorPct);
    assert(config.normalCastMpDelta >= 0);
    assert(config.minimumFacingNorm > 0.0);
}

void assertCastOperationConfig(const BattleCastConfig& config, BattleOperationType operationType)
{
    const int operationIndex = battleOperationIndex(operationType);
    assertCastSharedConfig(config);
    assert(config.castFrames[operationIndex] > 0);
    assert(config.recoveryFrames[operationIndex] >= 0);
}

void assertCommittedCastInput(
    const BattleCastInput& input,
    const BattleCastSkillState& selectedSkill,
    BattleOperationType operationType)
{
    assertCastOperationConfig(input.config, operationType);
    assert(selectedSkill.id >= 0);
}

void assertCastIntentInput(const BattleCastInput& input, const BattleCastSkillState& selectedSkill)
{
    assertCastSharedConfig(input.config);
    assert(input.targetUnitId >= 0);
    assert(input.targetDistance > 0.0);
    assert(input.unit.meleeAttackReach > 0.0);
    assert(!input.unit.dashAttackEnabled || input.unit.dashAttackReach > 0.0);
    assert(selectedSkill.id >= 0);
    assert(selectedSkill.reach > 0.0);
}

int castFrameForOperation(const BattleCastConfig& config, BattleOperationType operationType)
{
    const int operationIndex = battleOperationIndex(operationType);
    assert(config.castFrames[operationIndex] > 0);
    return config.castFrames[operationIndex];
}

int cooldownForOperation(const BattleCastInput& input, const BattleCastSkillState& selectedSkill, BattleOperationType operationType)
{
    return battleActionCooldownFrames(
        input.config,
        operationType,
        input.unit.speed,
        selectedSkill.actProperty,
        input.unit.attackSpeedPct);
}

int recoveryFramesForOperation(const BattleCastConfig& config, BattleOperationType operationType)
{
    const int operationIndex = battleOperationIndex(operationType);
    assert(config.recoveryFrames[operationIndex] >= 0);
    return config.recoveryFrames[operationIndex];
}

int mpDeltaForCast(const BattleCastInput& input, bool ultimate)
{
    return ultimate ? -input.unit.maxMp : input.config.normalCastMpDelta;
}

double projectileSpeedForSkill(const BattleCastGeometry& geometry, const BattleCastSkillState& skill)
{
    assert(geometry.projectileSpeed > 0.0);
    assert(skill.projectileSpeedMultiplierPct > 0);
    return geometry.projectileSpeed * skill.projectileSpeedMultiplierPct / 100.0;
}

double strengthenedMeleeSpeed(const BattleCastConfig& config, const BattleCastSkillState& skill)
{
    assert(skill.selectDistance > 0);
    assert(skill.projectileSpeedMultiplierPct > 0);
    assert(config.strengthenedMeleeSelectDistanceDivisor > 0.0);
    return skill.selectDistance / config.strengthenedMeleeSelectDistanceDivisor
        * skill.projectileSpeedMultiplierPct / 100.0;
}

BattlePresentationColor ultimateTextColor()
{
    return { 255, 215, 0, 255 };
}

double spawnOffsetForOperation(const BattleCastGeometry& geometry, BattleOperationType operationType)
{
    if (operationType == BattleOperationType::RangedProjectile)
    {
        assert(geometry.projectileSpawnOffset > 0.0);
        return geometry.projectileSpawnOffset;
    }

    assert(geometry.meleeAttackEffectOffset > 0.0);
    return geometry.meleeAttackEffectOffset;
}

BattleAttackDelivery deliveryForCastAttack(
    BattleOperationType operationType)
{
    if (operationType == BattleOperationType::RangedProjectile)
    {
        return BattleAttackDelivery::projectile();
    }
    return BattleAttackDelivery::contact();
}

BattleAttackSpawnRequest makeBaseRequest(const BattleCastInput& input,
                                         const BattleCastSkillState& selectedSkill,
                                         BattleOperationType operationType,
                                         BattleAttackCastSubrequestKind kind, Pointf facing)
{
    BattleAttackSpawnRequest request{ BattleAttackPayload(
        deliveryForCastAttack(operationType),
        BattleProjectilePayloadClass::combat(),
        BattleAttackReflectionLineageKind::Ordinary) };
    request.initial.attackSourceUnitId = input.unit.id;
    request.initial.skillId = selectedSkill.id;
    request.initial.skillName = selectedSkill.name;
    request.initial.damageKind = BattleDamageKind::Skill;
    request.initial.skillHurtType = selectedSkill.hurtType;
    request.initial.skillMagicType = selectedSkill.magicType;
    request.initial.skillEffectId = selectedSkill.visualEffectId;
    request.initial.skillAttackerActProperty = selectedSkill.actProperty;
    request.initial.skillMagicPower = selectedSkill.magicPower;
    request.initial.operationType = operationType;
    request.initial.visualEffectId = selectedSkill.visualEffectId;
    request.initial.preferredTargetUnitId = input.targetUnitId;
    request.initial.position = input.unit.position + scaled(facing, spawnOffsetForOperation(input.geometry, operationType));
    request.initial.castSubrequestKind = kind;
    return request;
}

BattleAttackSpawnRequest makeSkillRequest(const BattleCastResult& result,
                                         const BattleCastInput& input,
                                         const BattleCastSkillState& selectedSkill,
                                         BattleOperationType operationType,
                                         BattleAttackCastSubrequestKind kind)
{
    const auto facing = castFacing(input);
    auto request = makeBaseRequest(input, selectedSkill, operationType, kind, facing);
    auto& hit = request.initial;
    const auto form = operationType == BattleOperationType::Melee || operationType == BattleOperationType::Dash
        ? BattleAttackForm::Melee
        : selectedSkill.form;
    hit.attackForm = form;
    const bool ultimate = result.decision.ultimate;
    const bool primary = kind == BattleAttackCastSubrequestKind::SkillHit;
    const auto& tags = input.attackTags;
    if (form == BattleAttackForm::Melee)
    {
        const bool strengthened = selectedSkill.strengthenedMelee
            || input.unit.operationCount >= input.config.strengthenedMeleeOperationCountThreshold;
        hit.totalFrame = input.config.meleeHitTotalFrame;
        if (ultimate || (primary && strengthened))
        {
            hit.totalFrame = input.config.strengthenedMeleeTotalFrame;
            hit.track = true;
            hit.velocity = scaled(facing, strengthenedMeleeSpeed(input.config, selectedSkill));
            hit.strengthPct = input.config.strengthenedMeleeStrengthPct;
        }
        hit.sharedMeleeSplashCount = (ultimate ? 1 : 0) + (primary ? selectedSkill.extraProjectileCount : 0);
        return request;
    }
    hit.bounceDamageReductionPerBouncePct = tags.chain.normalFalloffPct;
    if (form == BattleAttackForm::Chain)
    {
        const auto chain = battleChainDelivery(tags.chain, ultimate);
        hit.velocity = (input.targetPosition - hit.position) * .5f;
        hit.totalFrame = 2;
        hit.bounces.native = chain.bounceCount;
        hit.bounceDamageReductionPerBouncePct = chain.damageReductionPerBouncePct;
        hit.bounceRange = chain.bounceRange;
        hit.bounceChancePct = 100;
    }
    else
    {
        const double speed = projectileSpeedForSkill(input.geometry, selectedSkill);
        hit.skillProjectileSpeed = speed;
        hit.velocity = scaled(facing, battleAttackTravelSpeed(tags, form, ultimate, speed));
        hit.totalFrame = projectileFramesForSelectDistance(input.geometry, selectedSkill.selectDistance, speed,
            battleAttackExtraTravelPixels(tags, form, ultimate), selectedSkill.travelPct);
        hit.through = form == BattleAttackForm::Ranged;
        if (isBattleWave(hit.attackForm))
        {
            hit.delivery = BattleAttackDelivery::effect();
            hit.through = true;
            if (form == BattleAttackForm::Ring)
            {
                hit.position = input.unit.position;
                if (ultimate) hit.strengthPct += tags.ring.ultimateBonusPct;
            }
        }
        if (primary) hit.preferredTargetUnitId = -1;
    }
    if (primary) hit.additionalHitStrengthPcts.assign(selectedSkill.extraProjectileCount, 100);
    const auto followUp = tags.followUp(form, ultimate);
    hit.additionalHitStrengthPcts.insert(hit.additionalHitStrengthPcts.end(), followUp.count, followUp.strengthPct);
    return request;
}

std::vector<BattleAttackSpawnRequest> makeDashRequests(
    const BattleCastResult& result,
    const BattleCastInput& input,
    const BattleCastSkillState& selectedSkill)
{
    assert(input.unit.dashHitCount > 0);
    assert(input.geometry.dashHitPositionSpacing > 0.0);
    assert(input.geometry.dashHitFrameStep > 0);
    assert(!input.unit.emitDashFollowUpSkillAttack
        || (input.unit.dashFollowUpOperationType == BattleOperationType::Melee
            || input.unit.dashFollowUpOperationType == BattleOperationType::RangedProjectile));

    std::vector<BattleAttackSpawnRequest> requests;
    auto base = makeBaseRequest(
        input,
        selectedSkill,
        BattleOperationType::Dash,
        BattleAttackCastSubrequestKind::DashHit, castFacing(input));
    assert(input.unit.dashVelocity.norm() > input.config.minimumFacingNorm);
    const auto dashHitOffset = normalizedTo(
        input.unit.dashVelocity,
        input.geometry.dashHitPositionSpacing,
        input.config.minimumFacingNorm);
    for (int i = 0; i < input.unit.dashHitCount; ++i)
    {
        auto hit = base;
        hit.initial.position = base.initial.position + scaled(dashHitOffset, i - 1);
        hit.initial.velocity = input.unit.dashVelocity;
        hit.initialFrame = (i + 1) * input.geometry.dashHitFrameStep;
        hit.initial.totalFrame = input.config.dashHitTotalFrame;
        requests.push_back(hit);
    }

    if (input.unit.emitDashFollowUpSkillAttack)
    {
        requests.push_back(makeSkillRequest(
            result,
            input,
            selectedSkill,
            input.unit.dashFollowUpOperationType,
            BattleAttackCastSubrequestKind::DashFollowUpSkill));
    }
    return requests;
}

std::vector<BattleAttackSpawnRequest> makeAttackSpawnRequests(
    const BattleCastResult& result,
    const BattleCastInput& input,
    const BattleCastSkillState& selectedSkill)
{
    switch (result.decision.operationType)
    {
    case BattleOperationType::Melee:
    case BattleOperationType::RangedProjectile:
        return {makeSkillRequest(result, input, selectedSkill, result.decision.operationType,
            BattleAttackCastSubrequestKind::SkillHit)};
    case BattleOperationType::Dash:
        return makeDashRequests(result, input, selectedSkill);
    default:
        assert(false);
        return {};
    }
}

void retargetBlinkAttackSpawnRequests(
    const BattleActionCommitInput& input,
    const BattleRuntimeUnits& units,
    const BattleRuntimeUnit& source,
    const BattleRuntimeUnit& target,
    Pointf destination,
    BattleActionCommitResult& result)
{
    if (!input.hasCast)
    {
        return;
    }

    assert(input.cast.decision.targetUnitId >= 0);
    assert(input.committedFacing.norm() > 0.01);
    auto blinkFacing = target.motion.position - destination;
    assert(blinkFacing.norm() > 0.01);
    blinkFacing = normalizedTo(blinkFacing, 1.0, 0.01);
    const double rotation = deterministicAtan2(blinkFacing.y, blinkFacing.x)
        - deterministicAtan2(input.committedFacing.y, input.committedFacing.x);

    for (auto& request : result.attackSpawnRequests)
    {
        assert(request.initial.attackSourceUnitId == source.id);
        const auto sourceOffset = request.initial.position - source.motion.position;
        request.initial.position = destination + rotateBattlePoint(sourceOffset, rotation);
        if (request.initial.preferredTargetUnitId == input.cast.decision.targetUnitId)
        {
            request.initial.preferredTargetUnitId = target.id;
        }
        if (request.initial.attackForm == BattleAttackForm::Chain)
        {
            const auto& aimTarget = request.initial.preferredTargetUnitId >= 0
                ? units.requireCore(request.initial.preferredTargetUnitId)
                : target;
            request.initial.velocity = (aimTarget.motion.position - request.initial.position) * .5f;
            request.initial.totalFrame = 2;
        }
        else
        {
            request.initial.velocity = rotateBattlePoint(request.initial.velocity, rotation);
        }
    }
}

void appendBlinkTeleportDelta(
    const BattleActionCommitInput& input,
    int targetUnitId,
    bool selectedWeakest,
    double reach,
    const BattleRuntimeUnits& units,
    BattleActionCommitResult& result)
{
    const auto& target = units.requireCore(targetUnitId);

    std::vector<const BattleBlinkCell*> candidates;
    for (const auto& cell : input.blinkGeometry.cells)
    {
        if (!cell.walkable || cell.occupied)
        {
            continue;
        }
        if (cell.gridX == input.blinkGeometry.currentGridX
            && cell.gridY == input.blinkGeometry.currentGridY)
        {
            continue;
        }
        if (!battlePointSegmentWithinRadius(
                cell.position,
                target.motion.position,
                target.motion.position,
                reach))
        {
            continue;
        }
        candidates.push_back(&cell);
    }

    if (candidates.empty())
    {
        return;
    }

    const int selectedIndex = input.blinkCellRandomRoll % static_cast<int>(candidates.size());
    const auto& cell = *candidates[selectedIndex];
    auto facing = target.motion.position - cell.position;
    if (facing.norm() > 0.01)
    {
        facing = normalizedTo(facing, 1.0, 0.01);
    }

    retargetBlinkAttackSpawnRequests(
        input,
        units,
        units.requireCore(input.sourceUnitId),
        target,
        cell.position,
        result);

    result.blinkTeleports.push_back({
        input.sourceUnitId,
        targetUnitId,
        selectedWeakest,
        cell.gridX,
        cell.gridY,
        cell.position,
        facing,
    });
    BattleLogEvent log;
    log.type = BattleLogEventType::Status;
    log.sourceUnitId = input.sourceUnitId;
    log.targetUnitId = targetUnitId;
    log.segments = battleLogText(selectedWeakest ? "閃擊追殺" : "閃擊突襲", BattleLogTextTone::SkillName);
    result.logEvents.push_back(std::move(log));
}

void appendBlinkAttackCommand(
    const BattleActionCommitInput& input,
    const BattleRuntimeUnits& units,
    BattleActionCommitResult& result)
{
    if (input.mobility != CastMobilityPolicy::BlinkAttack)
    {
        return;
    }

    const auto& source = units.requireCore(input.sourceUnitId);
    BattleProjectileTargetingSystem targeting;
    const bool useWeakest = input.blinkUseWeakestTarget;
    int targetId = useWeakest
            ? targeting.selectWeakestVulnerableEnemy(
            units,
            source.team,
            input.blinkWeakTargetDefWeight)
        : targeting.selectRandomEnemy(
            units,
            source.team,
            input.blinkRandomRoll);
    if (targetId < 0 && useWeakest)
    {
        targetId = targeting.selectRandomEnemy(
            units,
            source.team,
            input.blinkRandomRoll);
    }
    if (targetId < 0)
    {
        return;
    }

    appendBlinkTeleportDelta(input, targetId, useWeakest, input.blinkReach, units, result);
    result.advanceBlinkTargetMode = true;
}

int dualWieldFollowUpTargetId(
    const BattleActionCommitInput& input,
    const BattleRuntimeUnits& units)
{
    assert(input.hasCast);
    assert(input.cast.decision.targetUnitId >= 0);

    const auto& source = units.requireCore(input.sourceUnitId);
    const auto& primary = units.requireCore(input.cast.decision.targetUnitId);
    const double primaryDistanceSquared = static_cast<double>(battleDistanceSquared2d(
        source.motion.position,
        primary.motion.position));
    const double maximumAlternateDistanceSquared = std::max(128.0 * 128.0, primaryDistanceSquared * 2.25);

    const BattleRuntimeUnit* selected = nullptr;
    double selectedDistanceSquared = 0.0;
    for (const auto& record : units.live())
    {
        const auto& candidate = record.core;
        if (candidate.team == source.team || candidate.id == primary.id)
        {
            continue;
        }
        const double distanceSquared = static_cast<double>(battleDistanceSquared2d(
            source.motion.position,
            candidate.motion.position));
        if (distanceSquared > maximumAlternateDistanceSquared)
        {
            continue;
        }
        if (!selected
            || distanceSquared < selectedDistanceSquared
            || (distanceSquared == selectedDistanceSquared && candidate.id < selected->id))
        {
            selected = &candidate;
            selectedDistanceSquared = distanceSquared;
        }
    }
    return selected ? selected->id : primary.id;
}

void retargetDualWieldFollowUp(
    BattleAttackSpawnRequest& request,
    const BattleRuntimeUnit& source,
    const BattleRuntimeUnit& target)
{
    auto direction = target.motion.position - source.motion.position;
    assert(direction.norm() > 0.01);

    const double spawnOffset = pointDistance(source.motion.position, request.initial.position);
    request.initial.position = source.motion.position + normalizedTo(direction, spawnOffset, 0.01);
    request.initial.preferredTargetUnitId = target.id;
    request.initial.requirePreferredTarget = true;
    request.initial.track = true;
    request.initial.through = false;

    double speed = request.initial.velocity.norm();
    if (speed <= 0.01)
    {
        const double remainingDistance = std::max(
            1.0,
            pointDistance(request.initial.position, target.motion.position));
        speed = remainingDistance / std::max(1, request.initial.totalFrame / 2);
    }
    request.initial.velocity = normalizedTo(direction, speed, 0.01);
}

void appendDualWieldFollowUp(
    const BattleActionCommitInput& input,
    const BattleRuntimeUnits& units,
    BattleActionCommitResult& result)
{
    if (!input.hasCast)
    {
        return;
    }

    if (!input.delayedAlternateAttack)
    {
        return;
    }
    const auto& behavior = *input.delayedAlternateAttack;
    assert(behavior.damagePct > 0);
    assert(behavior.attackerBlockGainChancePct > 0);
    assert(behavior.attackerBlockGainChancePct <= 100);
    assert(behavior.delayFrames > 0);
    assert(input.normalAttackActType >= 0);
    assert(!result.attackSpawnRequests.empty());

    const auto prototype = std::ranges::find_if(
        result.attackSpawnRequests,
        [](const BattleAttackSpawnRequest& request)
        {
            return request.provenance.mainProjectile;
        });
    assert(prototype != result.attackSpawnRequests.end());

    auto followUp = *prototype;
    followUp.initial.castSubrequestKind = BattleAttackCastSubrequestKind::DualWieldFollowUp;
    followUp.initial.roleAttackEchoActType = input.normalAttackActType;
    followUp.initial.skillName = "左右互搏";
    followUp.provenance.rootAttack = false;
    followUp.provenance.mainProjectile = false;
    followUp.provenance.propagation = CastPropagationPolicy::SuppressUltimateRules;
    followUp.provenance.origin = BattleAttackOriginKind::FollowUp;
    followUp.provenance.parentAttackId.reset();
    followUp.provenance.sharedHitGroupId = 0;
    followUp.initial.suppressNearbyTrackingProjectileProc = true;
    followUp.initial.bounces = {};
    followUp.initial.bounceRange = 0;
    followUp.initial.bounceChancePct = 0;
    followUp.initial.bounceRollPct = 0;
    followUp.initial.strengthPct = followUp.initial.strengthPct * behavior.damagePct / 100;
    followUp.initialFrame = 0;
    followUp.spawnDelayFrames = behavior.delayFrames;
    followUp.attackerDualWieldBlockGainChancePct = behavior.attackerBlockGainChancePct;

    const auto& source = units.requireCore(input.sourceUnitId);
    const int targetId = dualWieldFollowUpTargetId(input, units);
    retargetDualWieldFollowUp(followUp, source, units.requireCore(targetId));
    result.attackSpawnRequests.push_back(std::move(followUp));
}

}  // namespace

void appendCastActionStartOutput(BattleCastResult& result,
                                 const BattleCastInput& input,
                                 const BattleCastSkillState& selectedSkill);

BattleCastResult BattleCastPlanner::plan(const BattleCastInput& input) const
{
    assert(input.unit.id >= 0);

    BattleCastResult result;
    auto& decision = result.decision;
    decision.unitId = input.unit.id;
    decision.targetUnitId = input.targetUnitId;

    bool ultimate = false;
    const auto& selectedSkill = selectSkill(input, ultimate);
    decision.ultimate = ultimate;
    decision.skillId = selectedSkill.id;
    decision.soundId = selectedSkill.soundId;

    decision.reason = blockedReason(input);
    if (decision.reason != BattleCastBlockReason::None)
    {
        return result;
    }

    if (selectedSkill.id < 0)
    {
        decision.reason = BattleCastBlockReason::NoSkill;
        return result;
    }

    assertCastIntentInput(input, selectedSkill);

    CombatIntentInput intentInput;
    intentInput.canStartAttack = input.unit.canStartAttack;
    intentInput.hasEquippedSkill = input.unit.hasEquippedSkill;
    intentInput.ultimateReady = ultimate;
    intentInput.movementDashActive = input.unit.movementDashActive;
    intentInput.dashAttackEnabled = input.unit.dashAttackEnabled;
    intentInput.blinkAttackEnabled = input.unit.blinkAttackEnabled;
    intentInput.targetDistance = input.targetDistance;
    intentInput.meleeAttackReach = input.unit.meleeAttackReach;
    intentInput.dashAttackReach = input.unit.dashAttackReach;
    intentInput.plannedSkill = toCombatSkill(selectedSkill);

    auto intent = BattleCombatIntentPlanner().select(intentInput);
    decision.equipSkill = intent.equipPlannedSkill;
    decision.announceUltimate = intent.announceUltimate;
    decision.canCast = intent.startAttack;
    decision.operationType = intent.operationType;
    if (!decision.canCast)
    {
        decision.reason = input.unit.movementDashActive
            ? BattleCastBlockReason::MovementDashActive
            : !input.unit.canStartAttack
                ? BattleCastBlockReason::AttackNotReady
                : BattleCastBlockReason::OutOfRange;
        return result;
    }
    appendCastActionStartOutput(result, input, selectedSkill);
    return result;
}

BattleCastResult BattleCastPlanner::commitSelectedCast(
    const BattleCastInput& input,
    bool ultimate,
    BattleOperationType operationType) const
{
    const auto& selectedSkill = ultimate ? input.ultimateSkill : input.normalSkill;
    return commitSelectedCast(input, selectedSkill, ultimate, operationType);
}

BattleCastResult BattleCastPlanner::commitSelectedCast(
    const BattleCastInput& input,
    const BattleCastSkillState& selectedSkill,
    bool ultimate,
    BattleOperationType operationType) const
{
    assert(input.unit.id >= 0);
    assert(isBattleOperation(operationType));
    assert(selectedSkill.id >= 0);
    assertCastIntentInput(input, selectedSkill);

    BattleCastResult result;
    auto& decision = result.decision;
    decision.canCast = true;
    decision.ultimate = ultimate;
    decision.unitId = input.unit.id;
    decision.targetUnitId = input.targetUnitId;
    decision.skillId = selectedSkill.id;
    decision.soundId = selectedSkill.soundId;
    decision.operationType = operationType;

    appendCommittedCastOutput(result, input, selectedSkill);
    return result;
}

const BattleCastSkillState& BattleCastPlanner::selectSkill(const BattleCastInput& input, bool& ultimate) const
{
    ultimate = input.ultimateSkill.id >= 0 && input.unit.mp == input.unit.maxMp;
    if (ultimate)
    {
        return input.ultimateSkill;
    }
    return input.normalSkill;
}

BattleCastBlockReason BattleCastPlanner::blockedReason(const BattleCastInput& input) const
{
    if (!input.unit.alive)
    {
        return BattleCastBlockReason::Dead;
    }
    if (input.unit.frozen)
    {
        return BattleCastBlockReason::Frozen;
    }
    if (input.unit.stunned)
    {
        return BattleCastBlockReason::Stunned;
    }
    if (input.targetUnitId < 0)
    {
        return BattleCastBlockReason::NoTarget;
    }
    return BattleCastBlockReason::None;
}

void appendCastActionStartOutput(BattleCastResult& result,
                                 const BattleCastInput& input,
                                 const BattleCastSkillState& selectedSkill)
{
    assert(result.decision.canCast);
    assert(isBattleOperation(result.decision.operationType));
    assertCastOperationConfig(input.config, result.decision.operationType);
    assert(selectedSkill.id >= 0);

    result.animation.castFrame = castFrameForOperation(input.config, result.decision.operationType);
    result.animation.cooldownFrames = cooldownForOperation(input, selectedSkill, result.decision.operationType);
    result.animation.recoveryFrames = recoveryFramesForOperation(input.config, result.decision.operationType);
    result.cooldownDelta = result.animation.cooldownFrames;
    result.mpDelta = mpDeltaForCast(input, result.decision.ultimate);

    BattleGameplayEvent gameplayEvent;
    gameplayEvent.type = BattleGameplayEventType::CastStarted;
    gameplayEvent.sourceUnitId = input.unit.id;
    gameplayEvent.targetUnitId = input.targetUnitId;
    gameplayEvent.effectId = selectedSkill.id;
    gameplayEvent.skillId = selectedSkill.id;
    result.gameplayEvents.push_back(gameplayEvent);

    BattleLogEvent logEvent;
    logEvent.type = BattleLogEventType::Status;
    logEvent.sourceUnitId = input.unit.id;
    logEvent.targetUnitId = input.targetUnitId;
    logEvent.category = BattleLogCategory::Cast;
    logEvent.skillName = selectedSkill.name;
    logEvent.skillId = selectedSkill.id;
    if (selectedSkill.name.empty())
    {
        logEvent.segments = battleLogText("出手");
    }
    else
    {
        logEvent.segments = logSegments(
            "施放",
            std::pair{ BattleLogTextTone::SkillName, selectedSkill.name });
    }
    result.logEvents.push_back(std::move(logEvent));

    if (result.decision.announceUltimate && !selectedSkill.name.empty())
    {
        BattleVisualEvent textEvent;
        textEvent.type = BattleVisualEventType::FloatingText;
        textEvent.targetUnitId = input.unit.id;
        textEvent.text = selectedSkill.name;
        textEvent.skillName = selectedSkill.name;
        textEvent.textSize = 36;
        textEvent.color = ultimateTextColor();
        result.visualEvents.push_back(textEvent);
    }

    if (selectedSkill.visualEffectId >= 0)
    {
        BattleVisualEvent effectEvent;
        effectEvent.type = BattleVisualEventType::RoleEffect;
        effectEvent.sourceUnitId = input.unit.id;
        effectEvent.targetUnitId = input.unit.id;
        effectEvent.skillId = selectedSkill.id;
        effectEvent.attackForm = result.decision.operationType == BattleOperationType::Melee
            || result.decision.operationType == BattleOperationType::Dash
            ? BattleAttackForm::Melee
            : selectedSkill.form;
        effectEvent.skillMagicType = selectedSkill.magicType;
        effectEvent.velocity = (input.targetPosition - input.unit.position).normXYTo(1.0f);
        effectEvent.effectId = selectedSkill.visualEffectId;
        effectEvent.visualEffectId = selectedSkill.visualEffectId;
        effectEvent.durationFrames = result.animation.castFrame;
        result.visualEvents.push_back(effectEvent);
    }
}

void BattleCastPlanner::appendCommittedCastOutput(BattleCastResult& result,
                                                  const BattleCastInput& input,
                                                  const BattleCastSkillState& selectedSkill) const
{
    appendCastActionStartOutput(result, input, selectedSkill);
    assertCommittedCastInput(input, selectedSkill, result.decision.operationType);

    if (result.decision.operationType == BattleOperationType::Dash
        && input.unit.dashVelocity.norm() > input.config.minimumFacingNorm)
    {
        result.actionDashVelocity = input.unit.dashVelocity;
        result.actionDashFrames = result.animation.recoveryFrames;
        result.postDashRetreatVelocity = scaled(input.unit.dashVelocity, -1.0);
        result.postDashRetreatFrames = result.animation.recoveryFrames;
    }

    result.attackSpawnRequests = makeAttackSpawnRequests(result, input, selectedSkill);
    for (std::size_t index = 0; index < result.attackSpawnRequests.size(); ++index)
    {
        auto& provenance = result.attackSpawnRequests[index].provenance;
        provenance.rootAttack = index == 0;
        provenance.origin = index == 0
            ? BattleAttackOriginKind::Initial
            : BattleAttackOriginKind::CastDerived;
        provenance.propagation = index == 0
            ? CastPropagationPolicy::SourceRules
            : CastPropagationPolicy::SourceHitRulesOnly;
    }
    result.attackPattern.projectileCount = static_cast<int>(result.attackSpawnRequests.size());

}

BattleActionCommitResult BattleActionCommitSystem::commit(
    const BattleActionCommitInput& input,
    const BattleRuntimeUnits& units,
    BattleRuntimeRandom& random) const
{
    assert(input.sourceUnitId >= 0);
    assert(input.blinkRandomRoll >= 0);
    assert(input.strengthenedMeleeOperationCountThreshold >= 0);

    const auto& record = units.require(input.sourceUnitId);
    const auto& source = record.core;
    assert(source.operationCount >= 0);

    BattleActionCommitResult result;
    result.operationCount = source.operationCount;

    if (input.hasCast)
    {
        assert(input.cast.decision.canCast);
        result.attackSpawnRequests.insert(
            result.attackSpawnRequests.end(),
            input.cast.attackSpawnRequests.begin(),
            input.cast.attackSpawnRequests.end());
        result.operationCount = advanceOperationCountAfterCommittedCast(
            source.operationCount,
            input.cast.decision.ultimate,
            input.cast.decision.operationType,
            input.strengthenedMeleeOperationCountThreshold);
    }
    if (input.projectileBouncePrime.count > 0)
    {
        const auto prime = input.projectileBouncePrime;
        std::optional<int> retryRoll;
        for (auto& request : result.attackSpawnRequests)
        {
            if (!tryApplyProjectileBouncePrime(request, prime))
            {
                continue;
            }
            const int chancePct = request.initial.bounceChancePct;
            if (chancePct <= 0 || prime.rollPct < chancePct)
            {
                continue;
            }
            // Draw one retry sample per cast; each projectile tests against its own probability threshold.
            if (!retryRoll)
            {
                retryRoll = random.combatChanceRetry(
                    record.damage.luckChancePct(), prime.rollPct, [&]
                    {
                        return random.nextInt(100);
                    });
            }
            if (*retryRoll < chancePct)
            {
                request.initial.bounceRollPct = *retryRoll;
            }
        }
    }

    appendDualWieldFollowUp(input, units, result);
    appendBlinkAttackCommand(input, units, result);
    return result;
}

}  // namespace KysChess::Battle
