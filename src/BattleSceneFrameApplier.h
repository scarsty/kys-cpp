#pragma once

#include "BattlePlaybackPacing.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneCamera.h"
#include "BattleScenePresentationConstants.h"
#include "BattleSceneUnitStore.h"
#include "ChessEftIds.h"
#include "Point.h"
#include "Random.h"
#include "battle/BattlePresentation.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class BattleSceneFrameApplier
{
public:
    struct Bindings
    {
        BattleSceneUnitStore& units;
        std::deque<BattleAttackEffect>& attackEffects;
        std::deque<BattleRoleEchoEffect>& roleEchoEffects;
        std::deque<BattleTextEffect>& textEffects;
        BattleAreaEffectSnapshot& areaEffects;
        std::unordered_map<int, int>& hurtFlashTimers;
        RandomDouble& random;
        Pointf& cameraPosition;
        int& battleResult;
        BattlePlaybackPacing& playbackPacing;
        int& cameraShakeUpdatesRemaining;
        int& jitterX;
        int& jitterY;
        BattleSceneCamera& camera;
        BattleSceneCameraBounds& cameraBounds;
        bool& manualCameraEnabled;
    };

    explicit BattleSceneFrameApplier(Bindings bindings);

    template <class Effects>
    void apply(const KysChess::Battle::BattlePresentationFrame& frame, Effects& effects) const;

private:
    struct UnitView
    {
        Pointf position;
        int team = -1;
        int maxHp = 0;
    };

    template <class Effects>
    void applyDamageAndLifecycleEffects(const KysChess::Battle::BattlePresentationFrame& frame, Effects& effects) const;
    template <class Effects>
    void applyVisualEvent(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void applyImpactEvent(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void spawnFloatingText(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void spawnRoleEffect(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    void spawnRoleAttackEcho(const KysChess::Battle::BattleVisualEvent& event) const;
    template <class Effects>
    void spawnDamageNumber(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void spawnProjectile(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void moveProjectile(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void impactProjectile(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void expireProjectile(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    void cancelProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    template <class Effects>
    void bounceProjectile(const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;
    template <class Effects>
    void applyFrameEffects(const KysChess::Battle::BattlePresentationFrame& frame, Effects& effects) const;

    const KysChess::Battle::BattleRuntimeUnit* resolveRuntimeUnit(int unitId) const;
    std::optional<UnitView> resolveUnitView(int unitId) const;
    int resolveVisualTeam(int unitId) const;
    BattleAttackEffect* findProjectile(int projectileAttackId) const;
    BattleAttackEffect& createProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    template <class Effects>
    void applyProjectilePayload(BattleAttackEffect& effect, const KysChess::Battle::BattleVisualEvent& event, Effects& effects) const;

    Bindings bindings_;
};

namespace BattleSceneFrameApplierDetail
{
inline constexpr int HURT_FLASH_DURATION = 15;
inline constexpr int BLINK_SOUND_EFFECT_ID = 11;
inline constexpr int CAMERA_DEATH_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_BATTLE_END_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_DEATH_SLOW_FRAMES = 10;
inline constexpr int CAMERA_BATTLE_END_SLOW_FRAMES = 30;

inline Color toSceneColor(KysChess::Battle::BattlePresentationColor color)
{
    return { color.r, color.g, color.b, color.a };
}

inline float damageTextImpactScale(int damage, int maxHp)
{
    if (damage <= 0 || maxHp <= 0)
    {
        return 1.0f;
    }

    float ratio = static_cast<float>(damage) / static_cast<float>(maxHp);
    return (std::max)(0.0f, (std::min)(ratio / 0.2f, 1.0f));
}

inline int damageTextSize(int baseSize, int damage, int maxHp)
{
    float impactScale = damageTextImpactScale(damage, maxHp);
    float sizeScale = 0.82f + 0.18f * impactScale;
    return (std::max)(1, int(baseSize * sizeScale + 0.5f));
}

inline std::uint8_t damageTextAlpha(int damage, int maxHp)
{
    float impactScale = damageTextImpactScale(damage, maxHp);
    return static_cast<std::uint8_t>(192 + (255 - 192) * impactScale);
}

inline std::string damageNumberText(int damage, int criticalMultiplier)
{
    assert(damage > 0);
    assert(criticalMultiplier == 0 || criticalMultiplier >= 100);

    if (criticalMultiplier == 0)
    {
        return std::to_string(-damage);
    }
    return std::format(
        "-{} ({})",
        damage,
        KysChess::Battle::criticalMultiplierLabel(criticalMultiplier));
}

inline std::set<int> damagedUnitIdsFor(const std::vector<KysChess::Battle::BattleLogEvent>& logs)
{
    std::set<int> unitIds;
    for (const auto& log : logs)
    {
        if (log.type == KysChess::Battle::BattleLogEventType::Damage
            && log.amount > 0
            && log.targetUnitId >= 0)
        {
            unitIds.insert(log.targetUnitId);
        }
    }
    return unitIds;
}

inline std::vector<int> diedUnitIdsFor(const std::vector<KysChess::Battle::BattleGameplayEvent>& events)
{
    std::vector<int> unitIds;
    for (const auto& event : events)
    {
        if (event.type == KysChess::Battle::BattleGameplayEventType::UnitDied)
        {
            unitIds.push_back(event.targetUnitId);
        }
    }
    return unitIds;
}

inline void finishProjectile(BattleAttackEffect& effect, int fadeFrames)
{
    effect.Frame = std::max(effect.Frame, effect.TotalFrame - fadeFrames);
}

inline int projectileRelatedAttackIdFor(const KysChess::Battle::BattleVisualEvent& event)
{
    switch (event.type)
    {
    case KysChess::Battle::BattleVisualEventType::ProjectileCancelled:
    case KysChess::Battle::BattleVisualEventType::ProjectileBounced:
        return event.amount;
    default:
        return -1;
    }
}
}    // namespace BattleSceneFrameApplierDetail

template <class Effects>
void BattleSceneFrameApplier::apply(
    const KysChess::Battle::BattlePresentationFrame& frame,
    Effects& effects) const
{
    bindings_.units.updateCombatVisibility(frame.gameplayEvents);
    bindings_.areaEffects = { frame.frame, frame.areas };
    applyDamageAndLifecycleEffects(frame, effects);
    for (const auto& event : frame.visualEvents)
    {
        applyImpactEvent(event, effects);
    }
    for (const auto& event : frame.visualEvents)
    {
        applyVisualEvent(event, effects);
    }
    applyFrameEffects(frame, effects);
}

template <class Effects>
void BattleSceneFrameApplier::applyDamageAndLifecycleEffects(
    const KysChess::Battle::BattlePresentationFrame& frame,
    Effects& effects) const
{
    using namespace BattleSceneFrameApplierDetail;

    for (const int unitId : damagedUnitIdsFor(frame.logEvents))
    {
        const bool hasModernImpact = std::ranges::any_of(frame.visualEvents, [unitId](const auto& event)
            {
                return event.type == KysChess::Battle::BattleVisualEventType::ProjectileHit
                    && event.targetUnitId == unitId && event.skillId >= 0;
            });
        if (!hasModernImpact)
        {
            BattleAttackEffect effect;
            effect.FollowUnitId = unitId;
            effect.VisualEffectId = KysChess::EFT_HIT[int(bindings_.random.rand() * KysChess::EFT_HIT.size())];
            effect.Path = std::format("eft/eft{:03}", effect.VisualEffectId);
            effect.TotalEffectFrame = effects.effectFrameCount(effect.Path);
            effect.TotalFrame = effect.TotalEffectFrame;
            effect.VisualOnly = 1;
            bindings_.attackEffects.push_back(std::move(effect));
        }
        bindings_.hurtFlashTimers[unitId] = HURT_FLASH_DURATION;
    }

    for (const int unitId : diedUnitIdsFor(frame.gameplayEvents))
    {
        const auto& unit = bindings_.units.requireRuntimeUnit(unitId);
        bindings_.jitterX = bindings_.random.rand_int(2) - bindings_.random.rand_int(2);
        bindings_.jitterY = bindings_.random.rand_int(2) - bindings_.random.rand_int(2);
        if (!bindings_.manualCameraEnabled)
        {
            auto cameraFocus = unit.motion.position;
            cameraFocus.y -= unit.motion.position.z * 2.0f;
            bindings_.cameraPosition = BattleSceneCamera::clampCenter(cameraFocus, bindings_.cameraBounds);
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
        if (!bindings_.manualCameraEnabled)
        {
            bindings_.camera.focusOn(bindings_.cameraPosition, CAMERA_BATTLE_END_ZOOM_FRAMES);
        }
        bindings_.playbackPacing.startHitStop(60, CAMERA_BATTLE_END_SLOW_FRAMES);
        bindings_.cameraShakeUpdatesRemaining = 60;
    }
}

template <class Effects>
void BattleSceneFrameApplier::applyVisualEvent(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    using KysChess::Battle::BattleVisualEventType;
    switch (event.type)
    {
    case BattleVisualEventType::FloatingText:
        spawnFloatingText(event, effects);
        break;
    case BattleVisualEventType::RoleEffect:
        spawnRoleEffect(event, effects);
        break;
    case BattleVisualEventType::DamageNumber:
        spawnDamageNumber(event, effects);
        break;
    case BattleVisualEventType::CameraFocus:
        break;
    case BattleVisualEventType::RoleAttackEcho:
        spawnRoleAttackEcho(event);
        break;
    case BattleVisualEventType::ProjectileSpawned:
        spawnProjectile(event, effects);
        break;
    case BattleVisualEventType::ProjectileMoved:
        moveProjectile(event, effects);
        break;
    case BattleVisualEventType::ProjectileHit:
        impactProjectile(event, effects);
        break;
    case BattleVisualEventType::ProjectileExpired:
        expireProjectile(event, effects);
        break;
    case BattleVisualEventType::ProjectileTargetLost:
    case BattleVisualEventType::ProjectileCancelled:
        cancelProjectile(event);
        break;
    case BattleVisualEventType::ProjectileBounced:
        bounceProjectile(event, effects);
        break;
    }
}

template <class Effects>
void BattleSceneFrameApplier::applyImpactEvent(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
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

template <class Effects>
void BattleSceneFrameApplier::spawnFloatingText(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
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

template <class Effects>
void BattleSceneFrameApplier::spawnRoleEffect(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto unit = resolveUnitView(event.targetUnitId);
    assert(unit);

    BattleAttackEffect effect;
    effect.FollowUnitId = event.targetUnitId;
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.Pos = { 0.0f, 0.0f, ROLE_STATUS_EFT_Z_OFFSET };
    effect.VisualEffectId = KysChess::battleCastEffectId(event.skillId, event.effectId);
    effect.Path = std::format("eft/eft{:03}", effect.VisualEffectId);
    effect.RoleEffectType = event.roleEffectType;
    const bool isCue = event.roleEffectType != KysChess::Battle::BattleRoleEffectType::Standard;
    if (!isCue && event.skillId >= 0 && !KysChess::usesModernBattleEffect(event.skillId))
    {
        effect.WugongVfx = battleWugongVfxProfile(event.skillId, event.skillMagicType);
        effect.WugongPhase = BattleVfxPhase::Cast;
        effect.RenderDirection = event.velocity;
        effect.Pos = event.velocity * BattleQiHandReach;
        effect.TotalFrame = 10;
        effect.VisualOnly = 1;
        effect.VisualTeam = unit->team;
        bindings_.attackEffects.push_back(std::move(effect));
        return;
    }
    // 僅合併新增的語意提示；原有治療等 EFT 保留獨立播放。
    if (isCue && std::ranges::any_of(bindings_.attackEffects, [&](const BattleAttackEffect& active)
            {
                return active.VisualOnly && active.FollowUnitId == event.targetUnitId
                    && active.RoleEffectType == effect.RoleEffectType && active.Frame < active.TotalFrame;
            }))
    {
        return;
    }
    effect.Tint = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.TotalEffectFrame = effects.effectFrameCount(effect.Path);
    effect.TotalFrame = !isCue && event.durationFrames > 0 ? std::max(event.durationFrames, effect.TotalEffectFrame) : std::max(1, effect.TotalEffectFrame);
    if (!isCue && KysChess::usesModernBattleEffect(event.skillId))
    {
        // 起手提示跟隨手前方，只播一次短閃；不再於施術者身上重播舊彈道。
        effect.RenderDirection = event.velocity;
        effect.Pos = event.velocity * BattleQiHandReach;
        effect.Pos.z = 0.0f;
        effect.TotalFrame = effect.TotalEffectFrame;
        effect.Tint.a = 210;
    }
    effect.Frame = 0;
    effect.VisualOnly = 1;
    effect.VisualTeam = unit->team;
    bindings_.attackEffects.push_back(std::move(effect));
}

template <class Effects>
void BattleSceneFrameApplier::spawnDamageNumber(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto unit = resolveUnitView(event.targetUnitId);
    assert(unit);
    assert(event.amount > 0);

    BattleTextEffect effect;
    effect.Text = BattleSceneFrameApplierDetail::damageNumberText(event.amount, event.criticalMultiplier);
    effect.color = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.Pos = unit->position;
    effect.FollowUnitId = event.targetUnitId;
    effect.Size = BattleSceneFrameApplierDetail::damageTextSize(event.textSize, event.amount, unit->maxHp);
    if (event.criticalMultiplier > 0) effect.Size += 3;
    effect.color.a = BattleSceneFrameApplierDetail::damageTextAlpha(event.amount, unit->maxHp);
    bindings_.textEffects.push_back(std::move(effect));
}

template <class Effects>
void BattleSceneFrameApplier::spawnProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event, effects);
    if (!existing && KysChess::usesModernBattleEffect(event.skillId))
    {
        const int castId = KysChess::battleCastEffectId(event.skillId, event.visualEffectId);
        const bool hasRelease = std::ranges::any_of(bindings_.attackEffects, [&](const auto& active)
            { return active.FollowUnitId == event.sourceUnitId
                && active.VisualEffectId == castId && active.Frame <= 1; });
        if (!hasRelease)
        {
            auto cue = event;
            cue.targetUnitId = event.sourceUnitId;
            cue.velocity = bindings_.units.requireRuntimeUnit(event.sourceUnitId).motion.facing;
            cue.velocity.normXYTo(1.0f);
            spawnRoleEffect(cue, effects);
        }
    }
}

template <class Effects>
void BattleSceneFrameApplier::moveProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    if (existing) recordBattleProjectilePosition(effect, event.position);
    applyProjectilePayload(effect, event, effects);
}

template <class Effects>
void BattleSceneFrameApplier::impactProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event, effects);
    effect.ImpactPosition = bindings_.units.requireRuntimeUnit(event.targetUnitId).motion.position;
    effect.ImpactFrames = BattleImpactLightFrames;
    if (!effect.Through)
    {
        BattleSceneFrameApplierDetail::finishProjectile(effect, 8);
    }
    if (event.skillId >= 0)
    {
        // 接觸閃光跟隨受擊者的胸口，貫穿彈體繼續飛行。
        BattleAttackEffect impact;
        impact.VisualEffectId = event.skillId == 49 ? KysChess::EFT_MERIDIAN_IMPACT : KysChess::EFT_QI_IMPACT;
        impact.Path = std::format("eft/eft{:03}", impact.VisualEffectId);
        if (effect.WugongVfx)
        {
            impact.WugongVfx = effect.WugongVfx;
            impact.WugongPhase = BattleVfxPhase::Impact;
            impact.TotalEffectFrame = event.impactSceneShake > 0 ? 20 : 16;
            impact.Path.clear();
        }
        else impact.TotalEffectFrame = effects.effectFrameCount(impact.Path);
        impact.TotalFrame = impact.TotalEffectFrame;
        impact.FollowUnitId = event.targetUnitId;
        impact.RenderDirection = effect.RenderDirection;
        impact.VisualTeam = effect.VisualTeam;
        impact.SourceUnitId = event.sourceUnitId;
        impact.TargetUnitId = event.targetUnitId;
        impact.VisualOnly = 1;
        impact.Through = effect.Through;
        impact.Tint.a = 255;
        bindings_.attackEffects.push_back(std::move(impact));
    }
}

template <class Effects>
void BattleSceneFrameApplier::expireProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event, effects);
    BattleSceneFrameApplierDetail::finishProjectile(effect, 5);
}

template <class Effects>
void BattleSceneFrameApplier::bounceProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event, effects);
    BattleSceneFrameApplierDetail::finishProjectile(effect, 8);
}

template <class Effects>
void BattleSceneFrameApplier::applyFrameEffects(
    const KysChess::Battle::BattlePresentationFrame& frame,
    Effects& effects) const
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

template <class Effects>
void BattleSceneFrameApplier::applyProjectilePayload(
    BattleAttackEffect& effect,
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    effect.VisualOnly = 1;
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.Tint = { 255, 255, 255, 255 };
    effect.VisualTeam = resolveVisualTeam(event.sourceUnitId);
    effect.Through = event.through ? 1 : 0;
    effect.Pos = event.position;
    effect.Velocity = event.velocity;
    if (event.velocity.norm() > 0.01f) effect.RenderDirection = event.velocity;
    else if (event.skillId >= 0 && effect.RenderDirection.norm() == 0.0f)
        effect.RenderDirection = bindings_.units.requireRuntimeUnit(event.sourceUnitId).motion.facing;
    effect.TotalFrame = std::max(1, event.durationFrames);
    if (event.skillId >= 0 && !KysChess::usesModernBattleEffect(event.skillId))
    {
        effect.WugongVfx = battleWugongVfxProfile(event.skillId, event.skillMagicType);
        effect.Path.clear();
        effect.TotalEffectFrame = 1;
        return;
    }
    const int visualEffectId = KysChess::battleProjectileEffectId(event.skillId, event.visualEffectId);
    if (visualEffectId >= 0)
    {
        if (effect.VisualEffectId != visualEffectId)
        {
            effect.VisualEffectId = visualEffectId;
            effect.Path = std::format("eft/eft{:03}", visualEffectId);
            effect.TotalEffectFrame = effects.effectFrameCount(effect.Path);
        }
        effect.TotalFrame = std::max(effect.TotalFrame, effect.TotalEffectFrame);
    }
}
