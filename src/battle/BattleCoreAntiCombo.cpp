#include "BattleCoreAntiCombo.h"

#include "BattleEffectCommandSystem.h"
#include "BattleLogSegments.h"
#include "BattleRuntimeUnits.h"

#include <algorithm>
#include <cassert>

namespace KysChess::Battle::CoreDetail
{

namespace
{

BattleLogEvent makeAntiComboTransferLog(int sourceUnitId, int targetUnitId)
{
    BattleLogEvent log;
    log.type = BattleLogEventType::Status;
    log.sourceUnitId = sourceUnitId;
    log.targetUnitId = targetUnitId;
    log.segments = battleLogText("獨行轉移", BattleLogTextTone::SkillName);
    return log;
}

BattleRuntimeUnit* findAntiComboTransferTarget(
    BattleRuntimeState& state,
    int deadUnitId,
    int comboId)
{
    const auto& dead = state.units.requireCore(deadUnitId);
    BattleRuntimeUnit* best = nullptr;
    for (auto& candidateRecord : state.units.live())
    {
        auto& candidate = candidateRecord.core;
        if (candidate.id == dead.id || candidate.team != dead.team)
        {
            continue;
        }
        if (!candidateRecord.comboFacts.isMember(comboId))
        {
            continue;
        }
        if (candidateRecord.comboFacts.hasApplied(comboId))
        {
            continue;
        }
        if (!best || candidate.cost > best->cost)
        {
            best = &candidate;
        }
    }
    return best;
}

void applyRuntimeAntiComboTransfer(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    int deadUnitId,
    std::vector<BattleLogEvent>& logEvents)
{
    const auto& deadRecord = state.units.require(deadUnitId);
    // Clones retain active bonds for selectors and their own runtime rules, but are not
    // roster members and must not transfer the same reverse-bond effect again on death.
    if (deadRecord.core.cloneSourceUnitId >= 0)
    {
        return;
    }
    for (int comboId : deadRecord.comboFacts.appliedComboIds())
    {
        if (!state.antiComboIds.contains(comboId))
        {
            continue;
        }

        auto* target = findAntiComboTransferTarget(state, deadUnitId, comboId);
        if (!target)
        {
            continue;
        }

        auto& targetRecord = state.units.require(target->id);
        auto antiComboTransfer =
            BattleEffectCommandSystem::transferAntiComboInitialization(
                state.effectCommands,
                deadUnitId,
                target->id,
                target->team,
                comboId,
                state.movement.frame,
                &targetRecord.status.effects.nextNegativeEffectSequence);
        for (const auto& attributeDelta : antiComboTransfer.coreAttributeDeltas)
        {
            int* value = nullptr;
            switch (attributeDelta.attribute)
            {
            case BattleAttribute::MaxHp:
                value = &targetRecord.core.vitals.maxHp;
                break;
            case BattleAttribute::Attack:
                value = &targetRecord.core.stats.attack;
                break;
            case BattleAttribute::Defence:
                value = &targetRecord.core.stats.defence;
                break;
            case BattleAttribute::Speed:
                value = &targetRecord.core.stats.speed;
                break;
            case BattleAttribute::GuaranteedHit:
            case BattleAttribute::CriticalChance:
            case BattleAttribute::CriticalDamage:
            case BattleAttribute::DodgeChance:
            case BattleAttribute::MissChance:
            case BattleAttribute::BlockChance:
            case BattleAttribute::DamageReduction:
            case BattleAttribute::SkillDamage:
            case BattleAttribute::AttackSpeed:
            case BattleAttribute::MpRecoveryBonus:
            case BattleAttribute::StaggerResistance:
            case BattleAttribute::ProjectileReflectChance:
            case BattleAttribute::SkillReflectPercent:
            case BattleAttribute::CounterUltimateBlockChance:
            case BattleAttribute::CriticalAfterDodge:
            case BattleAttribute::DashChance:
                break;
            }
            assert(value);
            *value += attributeDelta.delta;
            if (attributeDelta.attribute == BattleAttribute::MaxHp)
            {
                targetRecord.core.vitals.hp = std::min(
                    targetRecord.core.vitals.hp,
                    targetRecord.core.vitals.maxHp);
            }
        }
        frame.queueEffectCommands(std::move(antiComboTransfer.commands));
        state.effectRules.appendAntiComboTransferredRules(
            deadUnitId,
            target->id,
            target->team,
            comboId);
        targetRecord.comboFacts.addApplied(comboId);
        logEvents.push_back(makeAntiComboTransferLog(deadUnitId, target->id));
    }
}

}  // namespace

void applyRuntimeDeathComboConsequences(
    BattleRuntimeState& state,
    BattleFrameContext& frame,
    const std::vector<int>& deadUnitIds,
    std::vector<BattleLogEvent>& logEvents)
{
    for (int deadUnitId : deadUnitIds)
    {
        applyRuntimeAntiComboTransfer(state, frame, deadUnitId, logEvents);
    }
}

}  // namespace KysChess::Battle::CoreDetail
