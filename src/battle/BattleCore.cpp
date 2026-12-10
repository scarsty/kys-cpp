#include "BattleCore.h"
#include "../Find.h"
#include "../ChessEftIds.h"
#include "BattleAreaEffectSystem.h"
#include "BattleEffectEventBridge.h"
#include "BattleFrameContext.h"
#include "BattleLogSegments.h"
#include "BattleProjectileEvents.h"
#include "BattleCoreActions.h"
#include "BattleCoreAttacks.h"
#include "BattleCoreDamage.h"
#include "BattleCoreEffects.h"
#include "BattleMovementPhysics.h"
#include "BattleRuntimeEffects.h"
#include <algorithm>
#include <cassert>
#include <format>
#include <memory_resource>
#include <optional>
#include <span>
#include <utility>



namespace KysChess::Battle
{


namespace
{


void prepareMovementAgents(BattleRuntimeState& state)
{
    for (auto& record : state.units.all())
    {
        const auto& unit = record.core;
        auto& agent = record.movement;
        agent.active = unit.feignedDeathFrames == 0
            && (unit.alive || needsCorpsePhysics(unit.alive, unit.motion.position, unit.motion.velocity));
        if (!unit.alive)
        {
            state.movement.movementReservations.erase(unit.id);
        }
    }

    for (auto it = state.movement.movementReservations.begin(); it != state.movement.movementReservations.end();)
    {
        const auto& unit = state.units.requireCore(it->first);
        if (!unit.alive)
        {
            it = state.movement.movementReservations.erase(it);
            continue;
        }
        ++it;
    }
}

BattleFrameVector<int> buildPhysicsResultIndexByUnitId(
    std::span<const BattleFrameMovementPhysicsUnitResult> physicsResults,
    std::pmr::memory_resource* frameMemoryResource)
{
    int maxUnitId = -1;
    for (const auto& result : physicsResults)
    {
        maxUnitId = std::max(maxUnitId, result.unitId);
    }
    BattleFrameVector<int> indexByUnitId(
        static_cast<std::size_t>(maxUnitId + 1),
        -1,
        frameMemoryResource);
    for (int i = 0; i < static_cast<int>(physicsResults.size()); ++i)
    {
        const int unitId = physicsResults[i].unitId;
        assert(unitId >= 0);
        indexByUnitId[static_cast<std::size_t>(unitId)] = i;
    }
    return indexByUnitId;
}

const BattleFrameMovementPhysicsUnitResult* findPhysicsResultByUnitId(
    std::span<const BattleFrameMovementPhysicsUnitResult> physicsResults,
    std::span<const int> physicsIndexByUnitId,
    int unitId)
{
    if (unitId < 0 || static_cast<std::size_t>(unitId) >= physicsIndexByUnitId.size())
    {
        return nullptr;
    }
    const int index = physicsIndexByUnitId[static_cast<std::size_t>(unitId)];
    return index >= 0 ? &physicsResults[static_cast<std::size_t>(index)] : nullptr;
}

BattleMovementPlanInput makeFrameMovementPlanInput(
    BattleRuntimeState& state,
    std::span<const BattleFrameMovementPhysicsUnitResult> physicsResults,
    std::span<const int> physicsIndexByUnitId,
    std::pmr::memory_resource* frameMemoryResource)
{
    BattleMovementPlanInput input(frameMemoryResource);
    input.frame = state.movement.frame;
    input.config = state.movement.config;
    input.terrainSource = &state.movement.terrain;
    input.terrainLayout = state.movement.terrainLayout;
    input.pathState = &state.movement.pathState;
    input.movementReservations = std::move(state.movement.movementReservations);
    input.yieldRequests = std::move(state.movement.yieldRequests);
    input.detourRequests = std::move(state.movement.detourRequests);
    input.units.reserve(state.units.size());

    for (const auto& record : state.units.live())
    {
        const auto& runtimeUnit = record.core;

        BattleUnitState movementUnit = makeBattleMovementPlanUnit(runtimeUnit, BattleRuntimeMoveSpeedDivisor);
        movementUnit.speed = static_cast<double>(
            effectAndAreaAdjustedSpeed(state, runtimeUnit.id, runtimeUnit.stats.speed))
            / BattleRuntimeMoveSpeedDivisor;
        const auto* postPhysics = findPhysicsResultByUnitId(
            physicsResults,
            physicsIndexByUnitId,
            runtimeUnit.id);
        if (postPhysics)
        {
            movementUnit.position = postPhysics->state.position;
            movementUnit.velocity = postPhysics->state.velocity;
        }
        movementUnit.canAttack = runtimeUnit.animation.cooldown == 0;
        movementUnit.canRepositionDuringCooldown = runtimeUnit.animation.cooldown > 0
            && runtimeUnit.canAttack && !runtimeUnit.haveAction && !record.frozen();
        if (movementUnit.speed <= 0.0 && runtimeUnit.stats.speed > 0)
        {
            movementUnit.speed = runtimeUnit.stats.speed;
        }
        movementUnit.taXue = CoreDetail::runtimeDashAttackEnabled(state, runtimeUnit.id);
        const auto& agent = record.movement;
        const auto& physics = postPhysics ? postPhysics->state : agent.physics;
        movementUnit.targetId = agent.targetId;
        movementUnit.assignedSlot = agent.assignedSlot;
        movementUnit.slotSwitchCooldownRemaining = agent.slotSwitchCooldownRemaining;
        movementUnit.dashFramesRemaining = physics.movementDashFrames;
        movementUnit.dashCooldownRemaining = physics.movementDashCooldown;
        movementUnit.postDashRetreatFramesRemaining = physics.postDashRetreatFrames;
        movementUnit.postDashChaosFramesRemaining = physics.postDashChaosFrames;
        movementUnit.movementDashSpreadFramesRemaining = physics.movementDashSpreadFrames;
        movementUnit.knockbackFramesRemaining = physics.knockbackFrames;
        movementUnit.knockbackControlFramesRemaining = physics.knockbackControlFrames;
        input.units.push_back(std::move(movementUnit));
    }

    return input;
}


BattleMovementPhysicsCollisionWorld makeMovementPhysicsCollisionWorld(
    const BattleRuntimeState& state,
    std::pmr::memory_resource* frameMemoryResource)
{
    BattleMovementPhysicsCollisionWorld collision(frameMemoryResource);
    collision.tileWidth = state.movementPhysics.terrain.tileWidth;
    collision.coordCount = state.movement.terrain.coordCount;
    collision.defaultSeparationDistance = state.movementPhysics.terrain.defaultSeparationDistance;
    collision.terrainSource = &state.movement.terrain;
    collision.units.reserve(state.units.size());
    for (const auto& record : state.units.all())
    {
        const auto& unit = record.core;
        collision.units.push_back({
            unit.id,
            unit.alive,
            unit.motion.position,
        });
    }
    return collision;
}

bool frozenUnitShouldAdvancePhysics(const BattleMovementPhysicsState& state)
{
    return state.knockbackFrames > 0 || state.knockbackControlFrames > 0;
}


BattleFrameVector<BattleFrameMovementPhysicsUnitResult> computeMovementPhysics(
    BattleRuntimeState& state,
    std::pmr::memory_resource* frameMemoryResource)
{
    BattleFrameVector<BattleFrameMovementPhysicsUnitResult> physicsResults(frameMemoryResource);
    if (state.units.empty())
    {
        return physicsResults;
    }
    if (state.movement.terrain.empty())
    {
        return physicsResults;
    }

    assert(state.movementPhysics.terrain.tileWidth > 0.0);
    assert(state.movement.terrain.coordCount > 0);
    assert(state.movementPhysics.terrain.defaultSeparationDistance > 0.0);

    auto collision = makeMovementPhysicsCollisionWorld(state, frameMemoryResource);
    physicsResults.reserve(state.units.size());

    for (auto& record : state.units.all())
    {
        auto& unit = record.core;
        assert(unit.id >= 0);
        auto& agent = record.movement;
        if (!agent.active)
        {
            continue;
        }
        auto& physics = agent.physics;

        BattleFrameMovementPhysicsUnitResult result;
        result.unitId = unit.id;
        result.state = physics;
        result.state.position = unit.motion.position;
        result.state.velocity = unit.motion.velocity;
        result.state.acceleration = unit.motion.acceleration;
        result.frozenFrames = record.frozenFrames();

        const bool frozenThisFrame = result.frozenFrames > 0;
        if (result.frozenFrames > 0)
        {
            --result.frozenFrames;
            if (!frozenUnitShouldAdvancePhysics(result.state))
            {
                physicsResults.push_back(std::move(result));
                continue;
            }
        }

        const bool actionDashActive = !frozenThisFrame && result.state.actionDashFrames > 0;
        result.actionDashActive = actionDashActive;

        BattleMovementPhysicsInput physicsInput;
        physicsInput.state = result.state;
        physicsInput.config = state.movementPhysics.config;
        physicsInput.collisionWorld = &collision;
        physicsInput.unitId = unit.id;
        physicsInput.currentPosition = unit.motion.position;
        physicsInput.actionDashActive = actionDashActive;
        physicsInput.unitAlive = unit.alive;
        physicsInput.ignoreUnitCollision = !unit.alive
            || battleMovementTaXueUnstable(
                CoreDetail::runtimeDashAttackEnabled(state, unit.id),
                result.state)
            || (result.state.knockbackFrames > 0
                && result.state.knockbackIgnoresUnitCollision);

        const bool cancelForcedMoveWhenBlocked = result.state.knockbackFrames > 0
            && result.state.knockbackCancelsWhenBlocked;
        const auto expectedKnockbackPosition =
            result.state.position + result.state.velocity;
        result.state = BattleMovementPhysicsSystem().advance(physicsInput);
        result.physicsAdvanced = true;
        if (cancelForcedMoveWhenBlocked
            && (result.state.position - expectedKnockbackPosition).norm() > 0.01)
        {
            result.state.position = result.state.knockbackOrigin;
        }

        if (auto* collisionUnit = tryFindById(collision.units, result.unitId))
        {
            collisionUnit->position = result.state.position;
        }
        physicsResults.push_back(std::move(result));
    }
    return physicsResults;
}

BattleTickResult commitFrameMovement(
    BattleRuntimeState& state,
    std::span<const BattleFrameMovementPhysicsUnitResult> physicsResults,
    std::span<const int> physicsIndexByUnitId,
    BattleTickResult movement)
{
    state.movement.frame = movement.frame;
    state.movement.movementReservations = std::move(movement.movementReservations);
    state.movement.yieldRequests = std::move(movement.yieldRequests);
    state.movement.detourRequests = std::move(movement.detourRequests);
    for (const auto& [unitId, decision] : movement.decisions)
    {
        auto& agent = state.units.require(unitId).movement;
        agent.targetId = decision.targetId;
        agent.assignedSlot = decision.slot;
        agent.slotSwitchCooldownRemaining = decision.slotSwitchCooldownRemaining;
    }

    const bool hasGridTransform = state.gridTransform.tileWidth > 0.0 && state.gridTransform.coordCount > 0;
    for (const auto& physicsResult : physicsResults)
    {
        auto& unit = state.units.requireCore(physicsResult.unitId);
        auto& physics = state.units.require(physicsResult.unitId).movement.physics;

        if (hasGridTransform)
        {
            state.units.setPosition(physicsResult.unitId, physicsResult.state.position, state.gridTransform);
        }
        else
        {
            unit.motion.position = physicsResult.state.position;
        }
        unit.motion.velocity = physicsResult.state.velocity;
        unit.motion.acceleration = physicsResult.state.acceleration;
        physics = physicsResult.state;
        state.units.require(physicsResult.unitId).commitFrozenPhysicsFrames(physicsResult.frozenFrames);
    }

    if (state.movement.terrain.empty())
    {
        return movement;
    }

    assert(state.gridTransform.tileWidth > 0.0);
    assert(state.gridTransform.coordCount > 0);

    for (const auto& [unitId, decision] : movement.decisions)
    {
        auto& runtimeUnit = state.units.requireCore(unitId);
        const auto action = decision.action;

        auto& physics = state.units.require(unitId).movement.physics;
        const auto* physicsResult = findPhysicsResultByUnitId(
            physicsResults,
            physicsIndexByUnitId,
            unitId);
        const bool wasActionDashActive = physicsResult && physicsResult->actionDashActive;
        if (physics.knockbackFrames > 0 || physics.knockbackControlFrames > 0
            || physics.actionDashFrames > 0 || wasActionDashActive)
        {
            continue;
        }

        Pointf syncedVelocity = decision.velocity;
        if (action == MovementAction::Move)
        {
            syncedVelocity = { 0.0f, 0.0f, decision.velocity.z };
        }

        const auto acceleration = runtimeUnit.motion.acceleration;
        const Pointf syncedPosition = action == MovementAction::Hold
            ? runtimeUnit.motion.position
            : decision.destination;
        // Movement preserves combat facing; casts and teleports update facing direction.
        state.units.setPosition(unitId, syncedPosition, state.gridTransform);
        runtimeUnit.motion.velocity = syncedVelocity;

        physics.position = syncedPosition;
        physics.velocity = syncedVelocity;
        physics.acceleration = acceleration;
        physics.movementDashFrames = decision.dashFramesRemaining;
        physics.movementDashCooldown = decision.dashCooldownRemaining;
        physics.movementDashSpreadFrames = decision.movementDashSpreadFramesRemaining;
        physics.postDashRetreatFrames = decision.postDashRetreatFramesRemaining;
        physics.postDashChaosFrames = decision.postDashChaosFramesRemaining;
        physics.knockbackFrames = decision.knockbackFramesRemaining;
        physics.knockbackControlFrames = decision.knockbackControlFramesRemaining;
    }
    return movement;
}

BattleTickResult advanceMotionFrame(
    BattleRuntimeState& state,
    std::pmr::memory_resource* frameMemoryResource)
{
    prepareMovementAgents(state);
    CoreDetail::refreshRuntimeMovementProfiles(state);
    auto physicsResults = computeMovementPhysics(state, frameMemoryResource);
    auto physicsIndexByUnitId = buildPhysicsResultIndexByUnitId(physicsResults, frameMemoryResource);
    auto movementInput = makeFrameMovementPlanInput(
        state,
        physicsResults,
        physicsIndexByUnitId,
        frameMemoryResource);
    auto movement = BattleMovementPlanner(std::move(movementInput)).tick();
    return commitFrameMovement(state, physicsResults, physicsIndexByUnitId, std::move(movement));
}


void completeFinishedRuntimeAttackWork(BattleRuntimeState& state)
{
    state.attacks.completeFinished(state.castLifecycle);
}

void eraseFinishedRuntimeAttacks(BattleRuntimeState& state)
{
    state.attacks.eraseFinished();
}

void discardBattleEndFrameContinuationWork(BattleFrameContext& frame)
{
    (void)frame.drainCommands();
    (void)frame.drainCurrentFrameAttacks();
    (void)frame.drainCurrentFrameDamage();
    (void)frame.drainAreaProjectileFollowUps();
    (void)frame.drainCastCommitBarriers();
    (void)frame.drainEffectCommandBatches();
}

void advanceFeignedDeaths(BattleRuntimeState& state, BattleFrameContext& frame, int frameNumber)
{
    std::vector<int> revivedUnitIds;
    for (auto& record : state.units.all())
    {
        auto& unit = record.core;
        if (unit.feignedDeathFrames == 0) continue;
        assert(!unit.alive && record.damage.feignedDeath && record.damage.feignedDeath->used);
        if (--unit.feignedDeathFrames > 0) continue;
        revivedUnitIds.push_back(unit.id);

        const auto& recovery = *record.damage.feignedDeath;
        const auto& config = recovery.config;
        unit.alive = true;
        unit.vitals.hp = std::max(1, static_cast<int>(
            static_cast<std::int64_t>(unit.vitals.maxHp) * config.hpPercent / 100));
        unit.vitals.mp = unit.vitals.maxMp;
        unit.animation = {};
        unit.animation.actType = -1;
        record.clearFrozen();
        // Reset only effect rule activation counts; preserve per-battle usage state for luck retry and feign death.
        state.effectRules.resetOwnerBattleActivationCounts(unit.id);

        auto log = CoreDetail::makeEffectLogEvent(state, recovery.binding, unit.id, frameNumber);
        log.statusId = BattleStatusSemanticId::Revived;
        log.amount = unit.vitals.hp;
        log.secondaryAmount = unit.vitals.mp;
        log.segments = battleLogText(std::format("假死復甦：恢復{}生命及全滿內力，周圍{}×{}格眩暈{}",
            unit.vitals.hp, config.stunWidthTiles, config.stunWidthTiles, BattleTerms::formatBattleSeconds(config.stunFrames)),
            BattleLogTextTone::Positive);
        frame.logEvents.push_back(std::move(log));
        frame.gameplayEvents.push_back({.type = BattleGameplayEventType::StatusApplied,
            .frame = frameNumber, .sourceUnitId = unit.id, .targetUnitId = unit.id,
            .amount = unit.vitals.hp, .statusId = BattleStatusSemanticId::Revived});
        frame.visualEvents.push_back(CoreDetail::roleEffectEvent(unit.id, KysChess::EFT_HEAL, 30));
    }
    for (int unitId : revivedUnitIds)
    {
        const auto& record = state.units.require(unitId);
        const auto& unit = record.core;
        const auto& recovery = *record.damage.feignedDeath;
        const auto& config = recovery.config;
        const double halfSide = config.stunWidthTiles * state.gridTransform.tileWidth / 2.0;
        std::vector<EffectCommand> commands;
        for (const auto& target : state.units.live())
        {
            if (target.core.team == unit.team
                || std::abs(target.core.motion.position.x - unit.motion.position.x) > halfSide
                || std::abs(target.core.motion.position.y - unit.motion.position.y) > halfSide) continue;
            const ApplyStatusAction stun{.status = BattleStatusKind::Stun,
                .durationFrames = config.stunFrames,
                .reapplication = StatusReapplicationPolicy::KeepLongerDuration};
            commands.push_back({.metadata = {.binding = recovery.binding, .ruleId = recovery.ruleId,
                .event = EffectEvent::FrameAdvanced, .targetOrder = static_cast<std::uint32_t>(commands.size()),
                .targetUnitId = target.id(), .eventSourceUnitId = unit.id},
                .value = prepareStatusApplication(stun, config.stunFrames, {}),
                .execution = {.frame = frameNumber}});
        }
        frame.queueEffectCommands(std::move(commands));
    }
}
}  // namespace

void cancelBattleRuntimeForBattleEnd(BattleRuntimeState& state, int frame)
{
    assert(state.result.ended);
    assert(frame >= 0);
    if (state.castLifecycle.snapshot().terminalState
        == BattleCastLifecycleTerminalState::BattleEnded)
    {
        return;
    }

    state.attacks.completeFinished(state.castLifecycle);
    state.attacks.cancelAllForBattleEnd(state.castLifecycle);
    state.attacks.clearCastContactSuppressions();
    state.nextFrame.cancelForBattleEnd(state.castLifecycle);

    for (const auto& [castId, context] : state.effectIntegration.casts)
    {
        (void)context;
        BattleEffectEventBridge().releaseCastScopedRules(state, castId);
    }
    state.effectIntegration.casts.clear();
    state.effectIntegration.appliedPerCastDamage.clear();
    state.effectIntegration.queuedCommandBatches.clear();
    state.effectIntegration.damageContinuations.clear();
    for (auto& unit : state.units.all())
    {
        unit.clearActionOwners();
    }
    state.castLifecycle.cancelOutstandingForBattleEnd(frame);
}

BattleDamageUnitState makeBattleDamageUnitState(
    const BattleRuntimeUnit& unit,
    const BattleDamageRuntimeUnit* runtime)
{
    return CoreDetail::makeBattleDamageUnitStateFromRuntime(unit, runtime);
}

void writeBattleDamageRuntimeUnit(BattleDamageRuntimeUnit& runtime, const BattleDamageUnitState& unit)
{
    CoreDetail::writeBattleDamageRuntimeUnitImpl(runtime, unit);
}

BattleFrameRunner::BattleFrameRunner()
    : frameMemoryStorage_(FrameMemoryBytes)
{
}

BattlePresentationFrame BattleFrameRunner::runFrame(BattleRuntimeState& state) const
{
    return runFrame(state, {});
}

BattlePresentationFrame BattleFrameRunner::runFrame(
    BattleRuntimeState& state,
    BattlePresentationFrame recycledPresentation) const
{
    assert(!state.units.empty());

    auto frame = BattleFrameContext::begin(
        state,
        std::move(recycledPresentation),
        frameMemoryStorage_.data(),
        frameMemoryStorage_.size());

    const int upcomingFrame = state.movement.frame + 1;
    for (auto& [unitId, guard] : state.effectCommands.guardCharges)
    {
        if (!state.units.requireCore(unitId).alive) continue;
        const int before = guard.charges;
        guard.advanceTo(upcomingFrame);
        if (guard.charges > before)
        {
            CoreDetail::appendStatusEventLog(frame.logEvents, unitId, unitId,
                std::format("輪轉護身：回復{}層（現有{}/{}層）",
                    guard.charges - before, guard.charges, guard.config.maximumCharges));
            auto& log = frame.logEvents.back();
            log.frame = upcomingFrame;
            log.skillName = "輪轉護身";
            log.amount = guard.charges - before;
            log.previousAmount = before;
            log.newAmount = guard.charges;
        }
    }
    CoreDetail::appendAreaLifecycleLogs(state, frame.logEvents,
        BattleAreaEffectSystem::removeExpired(state.areas, upcomingFrame), upcomingFrame);
    auto expiredDamageAbsorptions =
        BattleEffectCommandSystem::removeExpiredDamageAbsorptions(
            state,
            upcomingFrame);
    CoreDetail::appendDamageAbsorptionSettlements(
        state,
        frame,
        frame.currentFrameDamage(),
        expiredDamageAbsorptions,
        upcomingFrame);

    // One frame-start snapshot orders configured and status-owned rules
    // together. Commands are reduced before timers advance, so a configured
    // removal can suppress a later status rule while a surviving contribution
    // still receives its final eligible tick before expiry.
    auto deferredFrameEffectBatches = CoreDetail::dispatchFrameAdvancedEffects(
        state,
        frame,
        upcomingFrame);
    // Tick status timers after the merged per-frame rules have dispatched.
    CoreDetail::advanceStatus(state, frame.currentFrameDamage());
    advanceFeignedDeaths(state, frame, upcomingFrame);
    // Tick unit cooldown/action/MP timers.
    CoreDetail::advanceRuntimeUnits(state);
    CoreDetail::reduceEffectCommandBatches(state, frame, frame.currentFrameDamage());
    // Reduce early gameplay commands into concrete queues/state; currently mostly a pre-movement drain point.
    CoreDetail::reduceCommandsBeforeMovement(state, frame);
    // Advance and commit motion, e.g. physics and tactical movement.
    auto movement = advanceMotionFrame(state, frame.frameMemoryResource());
    // Start or commit unit actions, e.g. cast startup, attack spawn requests, blink teleports, action sounds.
    CoreDetail::advanceActionFrameUnits(state, frame, movement);
    // Typed cast-commit effects are delayed until every unit has selected its
    // action for this frame, then reduced before any resulting attack spawns.
    CoreDetail::reduceEffectCommandBatches(state, frame, frame.currentFrameDamage());
    CoreDetail::completeCastCommitBarriers(state, frame);
    // Reduce cast-release effects (e.g., on-cast MP restore, team shield, current-HP damage) before attacks/damage apply.
    CoreDetail::reduceCommandsBeforeAttacks(state, frame);
    // Spawn/tick attacks and resolve hits; hit commands are reduced immediately into damage/effect queues.
    CoreDetail::advanceAttacksAndResolveHits(state, frame);
    CoreDetail::appendAreaDamagePulses(state, frame);
    // Apply queued damage and lifecycle effects, e.g. HP loss, death, rescue, death AOE, battle end.
    CoreDetail::applyDamageAndLifecycle(state, frame);
    state.nextFrame.recycleDamage(frame.drainCurrentFrameDamage());
    if (state.result.ended)
    {
        appendProjectileStatusLogEvents(
            state.attacks,
            frame.attackEvents,
            frame.logEvents,
            true);
        CoreDetail::applyLateFrameMpRestores(state, frame);
        discardBattleEndFrameContinuationWork(frame);
        CoreDetail::emitPresentationFrame(state, frame);
        cancelBattleRuntimeForBattleEnd(state, state.result.endedFrame);
        return consumeBattleFrameContext(std::move(frame));
    }
    // Chain terminal logs are emitted after damage so the projectile visibly lands before the chain result.
    appendProjectileStatusLogEvents(state.attacks, frame.attackEvents, frame.logEvents, true);
    CoreDetail::applyLateFrameMpRestores(state, frame);
    for (auto& batch : deferredFrameEffectBatches)
    {
        frame.queueEffectCommandBatch(std::move(batch));
    }
    // Periodic auto-ultimates always execute during the deferred effect batch phase.
    CoreDetail::reduceEffectCommandBatches(
        state,
        frame,
        state.nextFrame.mutableDamageForReducer());
    // Reduce late commands from damage/combo lifecycle, e.g. auto-ultimate or death-triggered projectiles.
    CoreDetail::reduceCommandsAfterDamageLifecycle(state, frame);
    // Direct auto-ultimate commits share the typed commit pipeline. Reduce their
    // committed effects and any resulting gameplay commands before releasing the
    // commit barrier, including when the auto cast was created late in this frame.
    CoreDetail::reduceEffectCommandBatches(
        state,
        frame,
        state.nextFrame.mutableDamageForReducer());
    CoreDetail::reduceCommandsAfterDamageLifecycle(state, frame);
    CoreDetail::completeCastCommitBarriers(state, frame);
    // A cast may settle only after its final attack's damage/death descendants have
    // had a chance to reserve work. Keep finished attacks alive for presentation.
    completeFinishedRuntimeAttackWork(state);
    if (state.movement.frame < state.maximumFrames)
    {
        CoreDetail::dispatchReadyCastLifecycleEffects(state, frame);
    }
    assert(frame.drainCommands().empty());
    // Convert accumulated gameplay/log/visual events into the presentation frame consumed by the scene.
    CoreDetail::emitPresentationFrame(state, frame);
    // Runtime maintenance: remove projectiles/melee attacks whose animation lifetime has finished.
    eraseFinishedRuntimeAttacks(state);
    return consumeBattleFrameContext(std::move(frame));
}

}  // namespace KysChess::Battle
