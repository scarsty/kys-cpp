#include "BattleSceneFrameApplier.h"
#include "BattleSceneRenderMath.h"

#include <algorithm>
#include <cassert>
#include <utility>

BattleSceneFrameApplier::BattleSceneFrameApplier(Bindings bindings)
    : bindings_(bindings)
{
}

const KysChess::Battle::BattleRuntimeUnit* BattleSceneFrameApplier::resolveRuntimeUnit(int unitId) const
{
    if (unitId < 0)
    {
        return nullptr;
    }
    return &bindings_.units.requireRuntimeUnit(unitId);
}

std::optional<BattleSceneFrameApplier::UnitView> BattleSceneFrameApplier::resolveUnitView(int unitId) const
{
    if (unitId < 0)
    {
        return std::nullopt;
    }
    const auto* unit = resolveRuntimeUnit(unitId);
    assert(unit);
    return UnitView{
        unit->motion.position,
        unit->team,
        unit->vitals.maxHp,
    };
}

int BattleSceneFrameApplier::resolveVisualTeam(int unitId) const
{
    auto unit = resolveUnitView(unitId);
    return unit ? unit->team : -1;
}

BattleAttackEffect* BattleSceneFrameApplier::findProjectile(int projectileAttackId) const
{
    auto it = std::find_if(bindings_.attackEffects.begin(), bindings_.attackEffects.end(), [&](const auto& effect)
        {
            return effect.VisualAttackId == projectileAttackId;
        });
    return it == bindings_.attackEffects.end() ? nullptr : &*it;
}

BattleAttackEffect& BattleSceneFrameApplier::createProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    assert(event.effectId >= 0);

    BattleAttackEffect effect;
    effect.VisualAttackId = event.effectId;
    effect.VisualOnly = 1;
    effect.Frame = 0;
    if (event.sourceUnitId >= 0)
    {
        const auto& source = bindings_.units.requireRuntimeUnit(event.sourceUnitId);
        auto direction = source.motion.facing;
        direction.normXYTo(1.0f);
        effect.HasLaunchPose = event.velocity.norm() > 0.01f;
        effect.LaunchMuzzle = source.motion.position + direction * BattleQiHandReach;
    }
    bindings_.attackEffects.push_back(std::move(effect));
    return bindings_.attackEffects.back();
}

void BattleSceneFrameApplier::cancelProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    const auto cancel = [&](int attackId, bool destroyed)
    {
        auto* effect = findProjectile(attackId);
        if (!effect || !destroyed) return;
        BattleSceneFrameApplierDetail::finishProjectile(*effect, 5);
        if (effect->WugongVfx)
        {
            auto dissipate = *effect;
            dissipate.WugongPhase = BattleVfxPhase::Cancel;
            dissipate.Frame = 0;
            dissipate.TotalFrame = 10;
            dissipate.VisualAttackId = -1;
            dissipate.HasLaunchPose = false;
            dissipate.Trail.clear();
            bindings_.attackEffects.push_back(std::move(dissipate));
        }
    };
    cancel(event.effectId, event.projectileDestroyed
        || event.type == KysChess::Battle::BattleVisualEventType::ProjectileTargetLost);
    const int relatedAttackId = BattleSceneFrameApplierDetail::projectileRelatedAttackIdFor(event);
    if (relatedAttackId >= 0)
    {
        cancel(relatedAttackId, event.otherProjectileDestroyed);
    }
}

void BattleSceneFrameApplier::spawnRoleAttackEcho(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    assert(event.sourceUnitId >= 0);
    assert(event.targetUnitId >= 0);
    assert(event.animationActType >= 0);

    const auto& presentation = bindings_.units.requirePresentation(event.sourceUnitId);
    const int actType = BattleSceneRenderMath::resolveRenderFightStyle(
        presentation.fightFrames,
        event.animationActType);
    assert(actType >= 0);
    assert(presentation.fightFrames[actType] > 0);

    BattleRoleEchoEffect effect;
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.ActType = actType;
    effect.TotalFrame = presentation.fightFrames[actType] + BattleRoleEchoLingeringFrames;
    bindings_.roleEchoEffects.push_back(effect);
}
