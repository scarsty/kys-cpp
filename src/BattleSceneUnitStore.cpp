#include "BattleSceneUnitStore.h"

#include "BattleReport.h"
#include "BattleSceneRenderMath.h"

#include <cassert>
#include <algorithm>
#include <utility>

namespace
{
BattleSceneUnitPresentationState makeInitializedScenePresentationState(
    const KysChess::Battle::BattleRuntimeUnit& runtimeUnit)
{
    BattleSceneUnitPresentationState unit;
    unit.unitId = runtimeUnit.id;
    return unit;
}

}  // namespace

std::vector<int> BattleSceneUnitStore::initialize(
    const KysChess::Battle::BattleRuntimeSession& runtimeSession)
{
    runtime_session_ = &runtimeSession;
    presentation_.clear();
    return synchronizeRuntimeUnits();
}

std::vector<int> BattleSceneUnitStore::synchronizeRuntimeUnits()
{
    assert(runtime_session_);
    std::vector<int> addedUnitIds;
    for (const auto& runtimeUnit : runtime_session_->runtimeUnits())
    {
        assert(runtimeUnit.id >= 0);
        const auto requiredSize = static_cast<std::size_t>(runtimeUnit.id + 1);
        if (presentation_.size() < requiredSize)
        {
            presentation_.resize(requiredSize);
        }
        auto& state = presentation_[static_cast<std::size_t>(runtimeUnit.id)];
        if (state.unitId == -1)
        {
            state = makeInitializedScenePresentationState(runtimeUnit);
            addedUnitIds.push_back(runtimeUnit.id);
        }
        else
        {
            assert(state.unitId == runtimeUnit.id);
        }
    }
    return addedUnitIds;
}

const BattleSceneUnitPresentationState& BattleSceneUnitStore::requirePresentation(int unitId) const
{
    assert(unitId >= 0);
    assert(static_cast<std::size_t>(unitId) < presentation_.size());
    assert(presentation_[unitId].unitId == unitId);
    return presentation_[unitId];
}

BattleSceneUnitPresentationState& BattleSceneUnitStore::requirePresentation(int unitId)
{
    assert(unitId >= 0);
    assert(static_cast<std::size_t>(unitId) < presentation_.size());
    assert(presentation_[unitId].unitId == unitId);
    return presentation_[unitId];
}

const KysChess::Battle::BattleRuntimeUnit& BattleSceneUnitStore::requireRuntimeUnit(int unitId) const
{
    assert(runtime_session_);
    return runtime_session_->requireRuntimeUnit(unitId);
}

Pointf BattleSceneUnitStore::presentationPosition(int unitId) const
{
    const auto& motion = requirePresentation(unitId).postBattleMotion;
    return motion ? motion->position : requireRuntimeUnit(unitId).motion.position;
}

void BattleSceneUnitStore::advancePostBattleMotion()
{
    using namespace KysChess::Battle;
    assert(runtime_session_ && runtime_session_->runtime().result.ended);
    const auto& physics = runtime_session_->runtime().movementPhysics;
    BattleMovementPhysicsCollisionWorld collision;
    collision.tileWidth = physics.terrain.tileWidth;
    collision.coordCount = physics.terrain.coordCount;
    collision.walkableCellSource = &physics.terrain.walkableByCell;
    for (const auto& unit : runtimeUnits())
    {
        // 假死與生者保持結束幀；只有真正死亡的屍體延續既有物理。
        if (unit.alive || unit.feignedDeathFrames > 0) continue;
        auto& motion = requirePresentation(unit.id).postBattleMotion;
        if (!motion)
        {
            motion.emplace();
            motion->position = unit.motion.position;
            motion->velocity = unit.motion.velocity;
            motion->acceleration = unit.motion.acceleration;
        }
        if (!needsCorpsePhysics(false, motion->position, motion->velocity)) continue;
        BattleMovementPhysicsInput input;
        input.state = *motion;
        input.config = physics.config;
        input.collisionWorld = &collision;
        input.unitId = unit.id;
        input.currentPosition = motion->position;
        input.ignoreUnitCollision = true;
        input.unitAlive = false;
        *motion = BattleMovementPhysicsSystem().advance(input);
    }
}

std::vector<int> BattleSceneUnitStore::allyUnitIds() const
{
    assert(runtime_session_);
    std::vector<int> ids;
    for (const auto& unit : runtime_session_->runtimeUnits())
    {
        if (unit.alive && unit.team == 0)
        {
            ids.push_back(unit.id);
        }
    }
    return ids;
}

void BattleSceneUnitStore::setUnitShake(int unitId, int shake)
{
    requirePresentation(unitId).shake = shake;
}

void BattleSceneUnitStore::setFightFrames(int unitId, std::array<int, 5> fightFrames)
{
    requirePresentation(unitId).fightFrames = fightFrames;
}

void BattleSceneUnitStore::decreaseTransientPresentationState()
{
    for (auto& state : presentation_)
    {
        BattleSceneRenderMath::decreaseToZero(state.shake);
        BattleSceneRenderMath::decreaseToZero(state.attention);
    }
}

void BattleSceneUnitStore::updateCombatVisibility(
    std::span<const KysChess::Battle::BattleGameplayEvent> events)
{
    // 揭露參戰棋子本身；不擴大地形視野，也不讓屍體提供視線。
    for (auto& state : presentation_)
        BattleSceneRenderMath::decreaseToZero(state.combatRevealFrames);
    auto reveal = [this](int unitId)
    {
        if (unitId >= 0) requirePresentation(unitId).combatRevealFrames = 18;
    };
    const auto& runtime = runtime_session_->runtime();
    for (const auto& record : runtime.units.all())
    {
        if (!record.core.alive) continue;
        if (record.core.animation.actType >= 0) reveal(record.core.id);
        if (record.action.pendingCast)
        {
            reveal(record.core.id);
            if (record.core.team == 0) reveal(record.action.pendingCast->targetUnitId);
        }
    }
    for (const auto& attack : runtime.attacks.attacks)
    {
        if (attack.finishReason || attack.frame < 0 || attack.noHurt) continue;
        reveal(attack.state.attackSourceUnitId);
        if (requireRuntimeUnit(attack.state.attackSourceUnitId).team == 0)
            reveal(attack.state.preferredTargetUnitId);
    }
    for (const auto& event : events)
    {
        using KysChess::Battle::BattleGameplayEventType;
        if (event.type == BattleGameplayEventType::CastStarted
            || event.type == BattleGameplayEventType::AttackSpawned
            || event.type == BattleGameplayEventType::ProjectileHit
            || event.type == BattleGameplayEventType::DamageApplied)
        {
            reveal(event.sourceUnitId);
            reveal(event.targetUnitId);
        }
    }
}

bool BattleSceneUnitStore::combatVisible(int unitId) const
{
    return requirePresentation(unitId).combatRevealFrames > 0;
}

BattlePostBattleSummary BattleSceneUnitStore::makePostBattleSummary(
    const BattleReport& report,
    int battleResult) const
{
    assert(runtime_session_);
    BattlePostBattleSummary summary;
    summary.outcome = runtime_session_->runtime().result.outcome;
    summary.battleResult = battleResult;

    auto append = [this, &report](const KysChess::Battle::BattleRuntimeUnit& source, std::vector<BattlePostBattleUnitSummary>& target)
    {
        BattlePostBattleUnitSummary unit;
        unit.identity = source.identity();
        unit.star = source.star;
        unit.tier = source.cost;
        unit.chessInstanceId = source.chessInstanceId;
        unit.hp = source.vitals.maxHp;
        unit.maxHp = source.vitals.maxHp;
        unit.attack = source.stats.attack;
        unit.defence = source.stats.defence;
        unit.speed = source.stats.speed;
        unit.weaponId = source.weaponId;
        unit.armorId = source.armorId;
        unit.skillNames = source.skillNames;
        unit.hpRemaining = source.vitals.hp;
        unit.maxHpRemaining = source.vitals.maxHp;
        unit.dead = !source.alive;
        unit.cancelDmg = report.projectilePotentialDamageCancelledForUnit(source.id);
        target.push_back(std::move(unit));
    };

    for (const auto& unit : runtime_session_->runtimeUnits())
    {
        if (unit.team == 0)
        {
            append(unit, summary.allies);
        }
        else if (unit.team == 1)
        {
            append(unit, summary.enemies);
        }
    }
    return summary;
}
