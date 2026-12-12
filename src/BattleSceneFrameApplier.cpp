#include "BattleSceneFrameApplier.h"
#include "BattleSceneRenderMath.h"
#include "BattleStatusVfx.h"
#include "ChessEftIds.h"

#include <algorithm>
#include <cassert>
#include <ranges>
#include <utility>

BattleSceneFrameApplier::BattleSceneFrameApplier(Bindings bindings)
    : bindings_(bindings)
{
}

void BattleSceneFrameApplier::apply(
    const KysChess::Battle::BattlePresentationFrame& frame,
    BattleSceneFrameEffects& effects,
    BattleSceneCameraBounds cameraBounds,
    bool manualCameraEnabled) const
{
    bindings_.units.updateCombatVisibility(frame.gameplayEvents);
    bindings_.areaEffects = { frame.frame, frame.areas };
    applyDamageAndLifecycleEffects(frame, cameraBounds, manualCameraEnabled);
    for (const auto& event : frame.visualEvents)
    {
        applyImpactEvent(event, effects);
    }
    for (const auto& event : frame.visualEvents)
    {
        applyVisualEvent(event);
    }
    for (const int unitId : BattleSceneFrameApplierDetail::diedUnitIdsFor(frame.gameplayEvents))
    {
        // Do not keep cast or barrier effects attached to corpses; impacts are already world-anchored and finish naturally.
        std::erase_if(bindings_.attackEffects, [unitId](const auto& effect)
            { return effect.FollowUnitId == unitId; });
        bindings_.hurtFlashTimers.erase(unitId);
    }
    if (std::ranges::any_of(frame.gameplayEvents, [](const auto& event)
        { return event.type == KysChess::Battle::BattleGameplayEventType::BattleEnded; }))
    {
        // A landed chain carries its own impact, including the killing blow.
        std::erase_if(bindings_.attackEffects, [](const auto& effect) {
            if (isBattleConductionLink(effect) && effect.ImpactFrames > 0) return false;
            return effect.FollowUnitId >= 0 || (effect.WugongPhase != BattleVfxPhase::Impact
                && effect.WugongPhase != BattleVfxPhase::Strike);
        });
        bindings_.roleEchoEffects.clear();
    }
    applyFrameEffects(frame, effects);
}

void BattleSceneFrameApplier::applyDamageAndLifecycleEffects(
    const KysChess::Battle::BattlePresentationFrame& frame,
    BattleSceneCameraBounds cameraBounds,
    bool manualCameraEnabled) const
{
    using namespace BattleSceneFrameApplierDetail;

    for (const int unitId : damagedUnitIdsFor(frame.logEvents))
    {
        const bool hasModernImpact = std::ranges::any_of(frame.visualEvents, [unitId](const auto& event)
            {
                return event.type == KysChess::Battle::BattleVisualEventType::ProjectileHit
                    && event.targetUnitId == unitId;
            });
        if (!hasModernImpact)
        {
            // Poison and bleed ticks already have subtle status pulses; direct damage uses the unit contact animation as well.
            const auto hit = std::ranges::find_if(frame.logEvents, [unitId](const auto& log)
                { return log.type == KysChess::Battle::BattleLogEventType::Damage
                    && log.targetUnitId == unitId && log.amount > 0
                    && log.damageKind != KysChess::BattleDamageKind::Poison
                    && log.damageKind != KysChess::BattleDamageKind::Bleed; });
            if (hit != frame.logEvents.end())
            {
                BattleAttackEffect contact;
                contact.SourceUnitId = hit->sourceUnitId;
                contact.VisualTeam = resolveVisualTeam(hit->sourceUnitId);
                contact.WugongVfx = battleWugongVfxProfile(hit->visualEffectId);
                if (!contact.WugongVfx)
                    contact.WugongVfx = battleWugongVfxProfile(KysChess::EFT_DEFAULT_WUGONG);
                if (hit->sourceUnitId >= 0)
                    contact.RenderDirection = bindings_.units.requireRuntimeUnit(unitId).motion.position
                        - bindings_.units.requireRuntimeUnit(hit->sourceUnitId).motion.position;
                contact.ImpactPosition = bindings_.units.requireRuntimeUnit(unitId).motion.position;
                spawnContact(contact, unitId, false);
            }
        }
        bindings_.hurtFlashTimers[unitId] = HURT_FLASH_DURATION;
    }

    for (const int unitId : diedUnitIdsFor(frame.gameplayEvents))
    {
        const auto& unit = bindings_.units.requireRuntimeUnit(unitId);
        bindings_.jitterX = bindings_.random.rand_int(2) - bindings_.random.rand_int(2);
        bindings_.jitterY = bindings_.random.rand_int(2) - bindings_.random.rand_int(2);
        if (!manualCameraEnabled)
        {
            auto cameraFocus = unit.motion.position;
            cameraFocus.y -= unit.motion.position.z * 2.0f;
            bindings_.cameraPosition = BattleSceneCamera::clampCenter(cameraFocus, cameraBounds);
            bindings_.camera.focusOn(bindings_.cameraPosition, CAMERA_DEATH_ZOOM_FRAMES);
        }
        bindings_.playbackPacing.startHitStop(5, CAMERA_DEATH_SLOW_FRAMES);
        bindings_.cameraShakeUpdatesRemaining = 10;
    }

    for (const auto& event : frame.gameplayEvents)
    {
        if (event.type != KysChess::Battle::BattleGameplayEventType::BattleEnded
            || bindings_.battleResult != -1)
        {
            continue;
        }
        bindings_.battleResult = event.amount;
        if (!manualCameraEnabled)
        {
            bindings_.camera.focusOn(bindings_.cameraPosition, CAMERA_BATTLE_END_ZOOM_FRAMES);
        }
        bindings_.playbackPacing.startBattleEnd();
        bindings_.cameraShakeUpdatesRemaining = 6;
    }
}

void BattleSceneFrameApplier::applyVisualEvent(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    using KysChess::Battle::BattleVisualEventType;
    switch (event.type)
    {
    case BattleVisualEventType::FloatingText:
        spawnFloatingText(event);
        break;
    case BattleVisualEventType::RoleEffect:
        spawnRoleEffect(event);
        break;
    case BattleVisualEventType::DamageNumber:
        spawnDamageNumber(event);
        break;
    case BattleVisualEventType::CameraFocus:
        break;
    case BattleVisualEventType::RoleAttackEcho:
        spawnRoleAttackEcho(event);
        break;
    case BattleVisualEventType::ProjectileSpawned:
        spawnProjectile(event);
        break;
    case BattleVisualEventType::ProjectileMoved:
        moveProjectile(event);
        break;
    case BattleVisualEventType::ProjectileHit:
        impactProjectile(event);
        break;
    case BattleVisualEventType::PullContact:
    {
        BattleAttackEffect bell;
        bell.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
        bell.AttackForm = KysChess::Battle::BattleAttackForm::Ranged;
        bell.SourceUnitId = event.sourceUnitId;
        bell.VisualTeam = resolveVisualTeam(event.sourceUnitId);
        bell.ImpactPosition = event.position;
        bell.RenderDirection = event.velocity;
        bell.TautCord = true;
        spawnContact(bell, event.targetUnitId, true);
        break;
    }
    case BattleVisualEventType::ProjectileExpired:
        expireProjectile(event);
        break;
    case BattleVisualEventType::ProjectileTargetLost:
    case BattleVisualEventType::ProjectileCleared:
        dissipateProjectile(event);
        break;
    case BattleVisualEventType::ProjectileBounced:
        bounceProjectile(event);
        break;
    }
}

void BattleSceneFrameApplier::applyImpactEvent(
    const KysChess::Battle::BattleVisualEvent& event,
    BattleSceneFrameEffects& effects) const
{
    if (event.type != KysChess::Battle::BattleVisualEventType::ProjectileHit)
    {
        return;
    }

    bindings_.units.setUnitShake(event.targetUnitId, event.impactUnitShake);
    if (event.impactEffectSoundId >= 0)
    {
        effects.playEffectSound(event.impactEffectSoundId);
    }
    if (event.impactSceneShake > 0)
    {
        bindings_.cameraShakeUpdatesRemaining = event.impactSceneShake;
    }
    if (event.impactRumble)
    {
        effects.rumble(100, 100, 50);
    }
}

void BattleSceneFrameApplier::spawnFloatingText(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    BattleTextEffect effect;
    effect.Text = event.text;
    effect.color = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    if (auto unit = resolveUnitView(event.targetUnitId))
    {
        effect.Pos = unit->position;
        effect.FollowUnitId = event.targetUnitId;
    }
    else
    {
        effect.Pos = event.position;
    }
    effect.Size = event.textSize;
    effect.Type = event.textMotionType;
    bindings_.textEffects.push_back(std::move(effect));
}

void BattleSceneFrameApplier::spawnRoleEffect(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    // Status presentation layer plays unit feedback uniformly, preserving full animation and unit anchoring like block cues.
    if (BattleStatusVfx::handlesRoleEffect(event)) return;
    auto unit = resolveUnitView(event.targetUnitId);
    assert(unit);

    BattleAttackEffect effect;
    effect.FollowUnitId = event.fixedWorldPosition ? -1 : event.targetUnitId;
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.Pos = event.fixedWorldPosition ? event.position : Pointf{0.0f, 0.0f, ROLE_STATUS_EFT_Z_OFFSET};
    effect.VisualEffectId = event.effectId;
    effect.AttackForm = event.attackForm;
    effect.RoleEffectType = event.roleEffectType;
    effect.UltimateCast = event.ultimateCast;
    effect.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
    if (effect.WugongVfx)
    {
        effect.VisualEffectId = effect.WugongVfx->id;
        effect.CommonVfx.reset();
        effect.WugongPhase = BattleVfxPhase::Cast;
        effect.RenderDirection = event.velocity;
        effect.Pos = event.velocity * BattleQiHandReach;
        effect.TotalEffectFrame = effect.WugongVfx->cast.count;
        effect.TotalFrame = effect.WugongVfx->signature ? effect.WugongVfx->cast.count : 10;
        effect.VisualTeam = unit->team;
        bindings_.attackEffects.push_back(std::move(effect));
        return;
    }
    effect.CommonVfx = battleCommonVfxForEft(event.effectId);
    const int clipFrames = effect.CommonVfx ? battleCommonVfxClip(*effect.CommonVfx).count : 0;
    if (clipFrames <= 0) return;
    effect.Tint = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.TotalEffectFrame = clipFrames;
    effect.TotalFrame = event.durationFrames > 0 ? std::max(event.durationFrames, effect.TotalEffectFrame) : effect.TotalEffectFrame;
    effect.Frame = 0;
    effect.VisualTeam = unit->team;
    bindings_.attackEffects.push_back(std::move(effect));
}

void BattleSceneFrameApplier::spawnDamageNumber(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto unit = resolveUnitView(event.targetUnitId);
    assert(unit);
    assert(event.amount > 0);

    // Rapid hits on the same target merge into one number without resetting lifetime, so continuous damage does not keep text stuck onscreen.
    const auto recent = std::ranges::find_if(bindings_.textEffects, [&](const auto& text) {
        return text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0
            && text.CriticalMultiplier == event.criticalMultiplier
            && text.Frame <= BattleDamageMergeFrames;
    });
    const int damage = event.amount + (recent == bindings_.textEffects.end() ? 0 : recent->DamageAmount);
    const int size = BattleSceneFrameApplierDetail::damageTextSize(event.textSize, damage, unit->maxHp)
        + (event.criticalMultiplier > 0 ? 3 : 0);
    const auto alpha = BattleSceneFrameApplierDetail::damageTextAlpha(damage, unit->maxHp);
    if (recent != bindings_.textEffects.end())
    {
        recent->Pos = unit->position;
        recent->DamageAmount = damage;
        recent->Text = BattleSceneFrameApplierDetail::damageNumberText(damage, event.criticalMultiplier);
        recent->Size = std::max(recent->Size, size);
        recent->color.a = std::max(recent->color.a, alpha);
        return;
    }
    // Keep one slot for normal damage; heavy or critical hits allow a second slot that may overlap.
    const bool hasCritical = std::ranges::any_of(bindings_.textEffects, [&](const auto& text) {
        return text.FollowUnitId == event.targetUnitId && text.CriticalMultiplier > 0;
    });
    const int maximum = event.criticalMultiplier > 0 || hasCritical || damage >= unit->maxHp / 5 ? 2 : 1;
    int active{};
    for (const auto& text : bindings_.textEffects)
        if (text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0) ++active;
    for (; active >= maximum; --active)
    {
        // Replace normal numbers first so a follow-up normal hit does not immediately overwrite a critical callout.
        auto oldest = std::ranges::find_if(bindings_.textEffects, [&](const auto& text) {
            return text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0
                && text.CriticalMultiplier == 0;
        });
        if (oldest == bindings_.textEffects.end())
            oldest = std::ranges::find_if(bindings_.textEffects, [&](const auto& text) {
                return text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0;
            });
        bindings_.textEffects.erase(oldest);
    }

    BattleTextEffect effect;
    effect.DamageAmount = damage;
    effect.CriticalMultiplier = event.criticalMultiplier;
    effect.Text = BattleSceneFrameApplierDetail::damageNumberText(damage, event.criticalMultiplier);
    effect.color = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.Pos = unit->position;
    effect.FollowUnitId = event.targetUnitId;
    effect.Size = size;
    effect.color.a = alpha;
    bindings_.textEffects.push_back(std::move(effect));
}

void BattleSceneFrameApplier::spawnProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event);
    // A bounce starts at the previous contact, not back at the caster's hand.
    if (!existing && !event.bounceSpawn && event.attackForm != KysChess::Battle::BattleAttackForm::Melee && event.skillId >= 0)
    {
        const bool hasRelease = std::ranges::any_of(bindings_.attackEffects, [&](const auto& active)
            { return active.FollowUnitId == event.sourceUnitId
                && active.Frame <= 1 && (effect.WugongVfx
                    ? active.WugongVfx && active.WugongPhase == BattleVfxPhase::Cast
                        && active.WugongVfx->id == effect.WugongVfx->id
                    : active.VisualEffectId == event.visualEffectId); });
        if (!hasRelease)
        {
            auto cue = event;
            cue.targetUnitId = event.sourceUnitId;
            cue.effectId = event.visualEffectId;
            cue.velocity = bindings_.units.requireRuntimeUnit(event.sourceUnitId).motion.facing;
            cue.velocity.normXYTo(1.0f);
            spawnRoleEffect(cue);
        }
    }
}

void BattleSceneFrameApplier::moveProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    if (existing) recordBattleProjectilePosition(effect, event.position);
    applyProjectilePayload(effect, event);
}

void BattleSceneFrameApplier::impactProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event);
    effect.ImpactPosition = BattleSceneFrameApplierDetail::impactPosition(event, bindings_.units);
    if (!isBattleConductionLink(effect) || !effect.Through)
        effect.ImpactFrames = BattleImpactLightFrames;
    if (event.jointCasterId >= 0)
        effect.CrossCutDirection = effect.ImpactPosition - bindings_.units.requireRuntimeUnit(event.jointCasterId).motion.position;
    if (!effect.Through)
    {
        BattleSceneFrameApplierDetail::finishProjectile(effect, 3);
    }
    // The moving head already flares on arrival. Piercing shots still need independent contacts.
    if (isBattleConductionLink(effect) && !effect.Through && effect.WugongVfx && effect.WugongVfx->spark)
        return;
    spawnContact(effect, event.targetUnitId, event.ultimateCast || event.impactSceneShake > 0);
}

void BattleSceneFrameApplier::spawnContact(const BattleAttackEffect& effect, int targetUnitId, bool strong) const
{
    const auto resolvedProfile = effect.WugongVfx ? effect.WugongVfx : battleWugongVfxProfile(KysChess::EFT_DEFAULT_WUGONG);
    if (!resolvedProfile) return;
    const auto& profile = *resolvedProfile;
    // Coalesce recent hits at the same spot into one primary contact so even mixed martial arts do not bury the unit.
    auto existingContact = std::ranges::find_if(bindings_.attackEffects, [&](const auto& active)
    {
        if (active.TargetUnitId != targetUnitId || active.WugongPhase != BattleVfxPhase::Impact) return false;
        return (active.Pos - effect.ImpactPosition).norm() <= 48;
    });
    const bool sameVolley = existingContact != bindings_.attackEffects.end() && existingContact->Frame < 6;
    const bool accented = effect.TautCord || effect.CrossCutDirection.has_value();
    if (sameVolley && (existingContact->TautCord || existingContact->CrossCutDirection
        || (!accented && (!strong || existingContact->UltimateCast)))) return;
    // Anchor the contact flash at the impact position so target or corpse motion does not drag it along.
    BattleAttackEffect impact;
    impact.AttackForm = effect.AttackForm;
    impact.WugongPhase = BattleVfxPhase::Impact;
    impact.VisualEffectId = profile.id;
    impact.WugongVfx = profile;
    impact.TotalEffectFrame = profile.impact.count;
    impact.TotalFrame = strong ? 14 : 8;
    if (effect.VisualAttackId >= 0 && effect.AttackForm == KysChess::Battle::BattleAttackForm::Ranged
        && !profile.signature)
        impact.TotalFrame = std::max(impact.TotalFrame, impact.TotalEffectFrame);
    else if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Melee && profile.id == KysChess::EFT_PALM_PROJECTILE)
        impact.TotalFrame = strong ? 16 : 14;
    else if (!strong && profile.signature)
        impact.TotalFrame = std::min(10, impact.TotalEffectFrame);
    impact.Pos = effect.ImpactPosition;
    impact.RenderDirection = effect.RenderDirection;
    impact.CrossCutDirection = effect.CrossCutDirection;
    impact.TautCord = effect.TautCord;
    impact.VisualTeam = effect.VisualTeam;
    impact.SourceUnitId = effect.SourceUnitId;
    impact.TargetUnitId = targetUnitId;
    impact.ImpactPosition = effect.ImpactPosition;
    impact.ImpactFrames = BattleImpactLightFrames;
    impact.Through = effect.Through;
    impact.UltimateCast = strong;
    impact.Tint.a = 255;
    if (existingContact == bindings_.attackEffects.end()) bindings_.attackEffects.push_back(std::move(impact));
    else
    {
        // Ultimates can upgrade an existing normal cue without rewinding its animation to frame zero.
        if (sameVolley && !accented) impact.Frame = existingContact->Frame;
        *existingContact = std::move(impact);
    }
}

void BattleSceneFrameApplier::expireProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event);
    BattleSceneFrameApplierDetail::finishProjectile(effect, 3);
    if (isBattleConductionLink(effect) && !effect.ImpactFrames) effect.Tint.a = 0;
}

void BattleSceneFrameApplier::bounceProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event);
    if (!KysChess::Battle::isBattleWave(effect.AttackForm))
    {
        BattleSceneFrameApplierDetail::finishProjectile(effect, 8);
    }
}

void BattleSceneFrameApplier::applyFrameEffects(
    const KysChess::Battle::BattlePresentationFrame& frame,
    BattleSceneFrameEffects& effects) const
{
    for (int soundId : frame.attackSoundIds)
    {
        effects.playAttackSound(soundId);
    }
    for (const auto& rumble : frame.rumbles)
    {
        effects.rumble(rumble.lowFrequency, rumble.highFrequency, rumble.durationMs);
    }
    for (int i = 0; i < frame.blinkSoundCount; ++i)
    {
        effects.playEffectSound(BattleSceneFrameApplierDetail::BLINK_SOUND_EFFECT_ID);
    }
}

void BattleSceneFrameApplier::applyProjectilePayload(
    BattleAttackEffect& effect,
    const KysChess::Battle::BattleVisualEvent& event) const
{
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.Tint = { 255, 255, 255, 255 };
    effect.VisualTeam = resolveVisualTeam(event.sourceUnitId);
    effect.Through = event.through ? 1 : 0;
    effect.UltimateCast = event.ultimateCast;
    effect.AttackForm = event.attackForm;
    effect.TravelOrigin = event.travelOrigin;
    effect.FanSlope = event.fanSlope;
    effect.TravelTarget = event.travelTarget;
    effect.Pos = effect.HoldPiercingContact && event.type == KysChess::Battle::BattleVisualEventType::ProjectileMoved
        ? effect.ImpactPosition : event.position;
    effect.Velocity = event.velocity;
    if (event.velocity.norm() > 0.01f) effect.RenderDirection = event.velocity;
    else if (event.skillId >= 0 && effect.RenderDirection.norm() == 0.0f)
        effect.RenderDirection = bindings_.units.requireRuntimeUnit(event.sourceUnitId).motion.facing;
    effect.TotalFrame = std::max(1, event.durationFrames);
    if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Chain)
    {
        effect.TotalFrame += BattleConductionFadeFrames;
        effect.Trail.clear();
    }
    effect.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
    // A bonus bounce can come from a skill without a chain of its own.
    if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Chain && (!effect.WugongVfx || !effect.WugongVfx->link))
    {
        const auto fallback = battleWugongVfxProfile(KysChess::EFT_DEFAULT_WUGONG);
        if (fallback && fallback->link) effect.WugongVfx = fallback;
    }
    if (effect.WugongVfx)
    {
        effect.WugongPhase = event.attackForm == KysChess::Battle::BattleAttackForm::Melee ? BattleVfxPhase::Strike : BattleVfxPhase::Flight;
        effect.VisualEffectId = effect.WugongVfx->id;
        if (event.attackForm == KysChess::Battle::BattleAttackForm::Melee)
        {
            effect.HasLaunchPose = false;
            effect.Trail.clear();
        }
        effect.CommonVfx.reset();
        effect.TotalEffectFrame = battleWugongClip(*effect.WugongVfx, effect.WugongPhase).count;
        return;
    }
    const int visualEffectId = event.visualEffectId;
    if (visualEffectId >= 0)
    {
        if (effect.VisualEffectId != visualEffectId)
        {
            effect.VisualEffectId = visualEffectId;
            effect.CommonVfx = battleCommonVfxForEft(visualEffectId);
            const int clipFrames = effect.CommonVfx ? battleCommonVfxClip(*effect.CommonVfx).count : 0;
            if (clipFrames <= 0)
            {
                effect.CommonVfx.reset();
                effect.TotalEffectFrame = 0;
            }
            else
            {
                effect.TotalEffectFrame = clipFrames;
            }
        }
        effect.TotalFrame = std::max(effect.TotalFrame, effect.TotalEffectFrame);
    }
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
    effect.Frame = 0;
    if (event.sourceUnitId >= 0)
    {
        const auto& source = bindings_.units.requireRuntimeUnit(event.sourceUnitId);
        auto direction = source.motion.facing;
        direction.normXYTo(1.0f);
        effect.HasLaunchPose = !event.bounceSpawn && event.velocity.norm() > 0.01f;
        effect.LaunchMuzzle = source.motion.position + direction * BattleQiHandReach;
    }
    bindings_.attackEffects.push_back(std::move(effect));
    return bindings_.attackEffects.back();
}

void BattleSceneFrameApplier::dissipateProjectile(
    const KysChess::Battle::BattleVisualEvent& event) const
{
    auto* effect = findProjectile(event.effectId);
    if (!effect) return;
    BattleSceneFrameApplierDetail::finishProjectile(*effect, 3);
    if (effect->WugongVfx)
    {
        auto dissipate = *effect;
        dissipate.WugongPhase = BattleVfxPhase::Dissipate;
        dissipate.Frame = 0;
        dissipate.TotalFrame = 6;
        dissipate.VisualAttackId = -1;
        dissipate.HasLaunchPose = false;
        dissipate.Trail.clear();
        bindings_.attackEffects.push_back(std::move(dissipate));
    }
    if (isBattleConductionLink(*effect)) effect->Tint.a = 0;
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
