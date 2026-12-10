#include "BattleCoreRescue.h"

#include "../ChessEftIds.h"
#include "BattleCoreActions.h"
#include "BattleCoreDamage.h"
#include "BattleHealSystem.h"
#include "BattleMath.h"
#include "BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>
#include <vector>

namespace KysChess::Battle::CoreDetail
{

namespace
{

void applyRescueDamageToRuntimeUnit(BattleRuntimeState& state, int unitId, int hp, int invincible)
{
    auto& unit = state.units.requireCore(unitId);
    unit.vitals.hp = hp;
    unit.invincible = invincible;
}

void applyRescuePositionToRuntimeUnit(BattleRuntimeState& state, int unitId, Pointf position)
{
    state.units.setPosition(unitId, position, state.gridTransform);
}

BattleRescueRepositionInput makeRescueInput(
    const BattleRuntimeState& state,
    BattleRescuePullMode mode,
    int pulledUnitId,
    int pullerTeam)
{
    BattleRescueRepositionInput input;
    input.mode = mode;
    input.pulledUnitId = pulledUnitId;
    input.pullerTeam = pullerTeam;
    input.units.reserve(state.units.size());
    for (const auto& unit : state.units.live())
    {
        BattleRescueUnitSnapshot snapshot;
        snapshot.id = unit.id();
        snapshot.team = unit.core.team;
        snapshot.hp = unit.core.vitals.hp;
        snapshot.maxHp = unit.core.vitals.maxHp;
        snapshot.cell = unit.core.grid;
        snapshot.isSummonedClone = unit.core.cloneSourceUnitId >= 0;
        snapshot.forcePullProtectRemaining = unit.forcePullProtectRemaining();
        snapshot.forcePullExecuteRemaining = unit.forcePullExecuteRemaining();
        if (mode == BattleRescuePullMode::Protect && unit.id() == pulledUnitId)
        {
            snapshot.healModifiers = statusHealModifiers(unit, BattleHealKind::Rescue);
        }
        input.units.push_back(std::move(snapshot));
    }
    return input;
}

bool rescueUnitUnattendedByTeam(
    const BattleRuntimeState& state,
    Pointf targetPosition,
    int team)
{
    assert(state.rescue.executeUnattendedRadius > 0.0);
    for (const auto& unit : state.units.live())
    {
        if (unit.core.team == team
            && battleDistance2d(unit.core.motion.position, targetPosition) <= state.rescue.executeUnattendedRadius)
        {
            return false;
        }
    }
    return true;
}

BattleAttackSpawnRequest makeRescueCounterAttackSpawn(
    BattleRuntimeState& state,
    const BattleRescueBasicCounterAttackCommand& command)
{
    const auto& config = state.rescue.counterAttack;
    assert(config.skillId >= 0);
    assert(config.visualEffectId >= 0);
    assert(config.projectileSpeed > 0.0);
    assert(config.meleeAttackEffectOffset > 0.0);

    const auto& attackerUnit = state.units.requireCore(command.attackerUnitId);
    const auto& targetUnit = state.units.requireCore(command.targetUnitId);

    auto direction = targetUnit.motion.position - attackerUnit.motion.position;
    if (direction.norm() <= 0.01)
    {
        direction = { 1, 0, 0 };
    }
    direction.normTo(1);

    BattleAttackSpawnRequest request{ BattleAttackPayload(
        BattleAttackDelivery::contact(),
        BattleProjectilePayloadClass::combat(),
        BattleAttackReflectionLineageKind::Ordinary) };
    request.initial.attackSourceUnitId = command.attackerUnitId;
    request.initial.skillId = config.skillId;
    request.initial.preferredTargetUnitId = command.targetUnitId;
    request.initial.requirePreferredTarget = true;
    request.initial.track = true;
    request.initial.operationType = BattleOperationType::Melee;
    request.initial.visualEffectId = config.visualEffectId;
    request.initial.position = attackerUnit.motion.position;
    request.initial.position.x += static_cast<float>(config.meleeAttackEffectOffset) * direction.x;
    request.initial.position.y += static_cast<float>(config.meleeAttackEffectOffset) * direction.y;
    request.initial.position.z += static_cast<float>(config.meleeAttackEffectOffset) * direction.z;
    request.initial.velocity = targetUnit.motion.position - request.initial.position;
    if (request.initial.velocity.norm() <= 0.01)
    {
        request.initial.velocity = direction;
    }
    request.initial.velocity.normTo(static_cast<float>(config.projectileSpeed));
    request.initial.totalFrame = std::max(
        config.minimumTotalFrames,
        battleTravelFrames2d(request.initial.position, targetUnit.motion.position, config.projectileSpeed)
            + config.totalFramePadding);

    const auto cast = state.castLifecycle.beginRootCast({
        .sourceUnitId = command.attackerUnitId,
        .magicId = config.skillId,
        .ultimate = false,
        .origin = CastOriginKind::RescueCounter,
        .propagation = CastPropagationPolicy::NoEffectRules,
    });
    const auto attack = state.castLifecycle.reserveAttack(
        cast.provenance.castId,
        {
            .origin = BattleAttackOriginKind::Scripted,
            .rootAttack = true,
            .mainProjectile = false,
            .propagation = CastPropagationPolicy::NoEffectRules,
        });
    request.provenance = attack.provenance;
    request.castWork = attack.work;
    state.castLifecycle.completeWork(cast.commitBarrier);
    return request;
}

void commitRescueResultToRuntime(
    BattleRuntimeState& state,
    const BattleRescueRepositionResult& result,
    std::vector<BattleLogEvent>& logEvents,
    std::vector<BattleVisualEvent>& visualEvents)
{
    assert(result.teleport.has_value());

    auto& pulled = state.units.requireCore(result.teleport->unitId);
    pulled.grid = result.teleport->destinationCell;
    applyRescuePositionToRuntimeUnit(state, pulled.id, result.teleport->destinationPosition);

    if (result.counterDelta.unitId >= 0)
    {
        state.units.require(result.counterDelta.unitId).applyRescueCounterDelta(result.counterDelta);
    }

    int appliedHeal{};
    if (result.heal.request)
    {
        assert(result.heal.targetUnitId == pulled.id);
        auto heal = BattleHealSystem().commit(state, *result.heal.request);
        appliedHeal = heal.appliedAmount;
        if (appliedHeal > 0)
        {
            visualEvents.push_back(CoreDetail::roleEffectEvent(
                pulled.id,
                KysChess::EFT_HEAL,
                CoreDetail::CoreRoleStatusEffectFrames));
        }
    }
    if (result.invincibility.frames > 0)
    {
        assert(result.invincibility.targetUnitId == pulled.id);
        pulled.invincible += result.invincibility.frames;
    }
    applyRescueDamageToRuntimeUnit(state, pulled.id, pulled.vitals.hp, pulled.invincible);

    if (result.basicCounterAttack)
    {
        state.nextFrame.queueAttack(makeRescueCounterAttackSpawn(state, *result.basicCounterAttack));
    }
    visualEvents.insert(
        visualEvents.end(),
        result.visualEvents.begin(),
        result.visualEvents.end());
    for (auto log : result.logEvents)
    {
        if (log.type == BattleLogEventType::Heal)
        {
            if (appliedHeal <= 0)
            {
                continue;
            }
            log.amount = appliedHeal;
        }
        logEvents.push_back(std::move(log));
    }
}

void tryApplyRescue(
    BattleRuntimeState& state,
    BattleRescuePullMode mode,
    int pulledUnitId,
    int pullerTeam,
    std::vector<BattleLogEvent>& logEvents,
    std::vector<BattleVisualEvent>& visualEvents)
{
    const auto rescue = state.rescue.reposition.resolve(makeRescueInput(state, mode, pulledUnitId, pullerTeam));
    if (rescue.teleport)
    {
        commitRescueResultToRuntime(state, rescue, logEvents, visualEvents);
    }
}

int hpBeforeDamage(const BattleDamageTransactionResult& transaction)
{
    return transaction.defender.vitals.hp - transaction.defenderDelta.hpDelta;
}

bool damageCrossedHpPctThreshold(
    const BattleDamageTransactionResult& transaction,
    int thresholdPct)
{
    assert(thresholdPct > 0);
    return hpBeforeDamage(transaction) * 100 > transaction.defender.vitals.maxHp * thresholdPct
        && transaction.defender.vitals.hp * 100 <= transaction.defender.vitals.maxHp * thresholdPct;
}

bool rescuePullerAvailable(
    const BattleRuntimeState& state,
    BattleRescuePullMode mode,
    int pullerTeam)
{
    for (const auto& record : state.units.all())
    {
        if (!record.core.alive || record.core.team != pullerTeam || record.core.cloneSourceUnitId >= 0)
        {
            continue;
        }

        if (mode == BattleRescuePullMode::Execute)
        {
            if (record.forcePullExecuteRemaining() > 0)
            {
                return true;
            }
        }
        else if (record.forcePullProtectRemaining() > 0)
        {
            return true;
        }
    }
    return false;
}

}  // namespace

void applyRescueRepositionForDamage(
    BattleRuntimeState& state,
    const BattleDamageTransactionResult& transaction,
    std::vector<BattleLogEvent>& logEvents,
    std::vector<BattleVisualEvent>& visualEvents)
{
    if (state.units.empty() || transaction.defender.vitals.maxHp <= 0 || !transaction.defender.alive)
    {
        return;
    }

    const bool crossedProtectThreshold = damageCrossedHpPctThreshold(transaction, 25);
    const bool crossedExecuteThreshold = state.rescue.executeUnattendedRadius > 0.0
        && damageCrossedHpPctThreshold(transaction, 15);
    if (!crossedProtectThreshold && !crossedExecuteThreshold)
    {
        return;
    }

    const auto& currentPulledBeforeRescue = state.units.requireCore(transaction.defender.id);
    const auto* attacker = transaction.attacker.id == OptionalDamageAttackerUnitId
        ? nullptr
        : &state.units.requireCore(transaction.attacker.id);
    const bool canProtect = crossedProtectThreshold
        && attacker
        && attacker->alive
        && attacker->team != currentPulledBeforeRescue.team;
    const bool protectPullerAvailable = canProtect
        && rescuePullerAvailable(state, BattleRescuePullMode::Protect, currentPulledBeforeRescue.team);
    const int executePullerTeam = 1 - currentPulledBeforeRescue.team;
    const bool executePullerAvailable = crossedExecuteThreshold
        && rescuePullerAvailable(state, BattleRescuePullMode::Execute, executePullerTeam);
    if (protectPullerAvailable)
    {
        tryApplyRescue(state, BattleRescuePullMode::Protect, transaction.defender.id,
            currentPulledBeforeRescue.team, logEvents, visualEvents);
    }

    if (executePullerAvailable)
    {
        const auto& currentPulled = state.units.requireCore(transaction.defender.id);
        if (currentPulled.vitals.hp * 100 <= transaction.defender.vitals.maxHp * 15
            && rescueUnitUnattendedByTeam(state, currentPulled.motion.position, executePullerTeam))
        {
            tryApplyRescue(state, BattleRescuePullMode::Execute, transaction.defender.id,
                executePullerTeam, logEvents, visualEvents);
        }
    }
}

std::optional<BattleRescueTeleportDelta> applyOpeningRangedReposition(
    BattleRuntimeState& state, BattleFrameContext& frame, const EffectSourceBinding& binding)
{
    assert(binding.kind == EffectSourceKind::Combo);
    refreshRuntimeMovementProfiles(state);
    std::vector<int> enemies;
    std::vector<int> members;
    for (const auto& record : state.units.live())
    {
        if (record.core.team != binding.sourceTeam)
        {
            if (record.core.style == CombatStyle::Ranged) enemies.push_back(record.id());
        }
        else if (record.core.cloneSourceUnitId < 0 && record.comboFacts.hasApplied(binding.sourceId))
        {
            members.push_back(record.id());
        }
    }
    if (enemies.empty() || members.empty()) return std::nullopt;
    std::ranges::sort(enemies);
    std::ranges::sort(members);
    const int enemyId = enemies[state.random.nextInt(static_cast<int>(enemies.size()))];
    const auto input = makeRescueInput(state, BattleRescuePullMode::Execute, enemyId, binding.sourceTeam);
    while (!members.empty())
    {
        const int index = state.random.nextInt(static_cast<int>(members.size()));
        const auto result = state.rescue.reposition.resolveAdjacent(input, members[index]);
        if (result.teleport)
        {
            commitRescueResultToRuntime(state, result, frame.logEvents, frame.visualEvents);
            return result.teleport;
        }
        members.erase(members.begin() + index);
    }
    return std::nullopt;
}

}  // namespace KysChess::Battle::CoreDetail
