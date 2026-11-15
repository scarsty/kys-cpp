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
    void spawnContact(const BattleAttackEffect& projectile, int targetUnitId, bool strong, Effects& effects) const;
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

inline std::string damageNumberText(int damage)
{
    assert(damage > 0);
    return std::to_string(-damage);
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
    for (const int unitId : BattleSceneFrameApplierDetail::diedUnitIdsFor(frame.gameplayEvents))
    {
        // 命中及起手特效在本幀建立後一併清除，避免跟著屍體飛出並帶走接觸光照。
        std::erase_if(bindings_.attackEffects, [unitId](const auto& effect)
            { return effect.FollowUnitId == unitId; });
        bindings_.hurtFlashTimers.erase(unitId);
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
                    && event.targetUnitId == unitId;
            });
        if (!hasModernImpact)
        {
            // 跳毒與流血已有細小狀態脈衝；直接傷害同樣走角色接觸動畫。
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
                    contact.WugongVfx = battleWugongVfxProfile(
                        battleWugongEftId(BattleVfxFamily::Palm, BattleVfxPhase::Flight));
                if (hit->sourceUnitId >= 0)
                    contact.RenderDirection = bindings_.units.requireRuntimeUnit(unitId).motion.position
                        - bindings_.units.requireRuntimeUnit(hit->sourceUnitId).motion.position;
                spawnContact(contact, unitId, false, effects);
            }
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
    effect.VisualEffectId = event.effectId;
    effect.Path = std::format("eft/eft{:03}", effect.VisualEffectId);
    effect.RoleEffectType = event.roleEffectType;
    const bool isCue = event.roleEffectType != KysChess::Battle::BattleRoleEffectType::Standard;
    if (isCue || event.effectId == KysChess::EFT_HEAL
        || (event.effectId >= KysChess::EFT_CUE_POSITIVE && event.effectId <= KysChess::EFT_CUE_FIRE))
    {
        const int accent = event.effectId == KysChess::EFT_HEAL ? 325
            : event.effectId == KysChess::EFT_CUE_CLEANSE ? 327 : 328;
        if (std::ranges::any_of(bindings_.attackEffects, [&](const auto& active)
            { return active.FollowUnitId == event.targetUnitId && active.AccentEftId >= 0
                && active.Frame < active.TotalFrame; })) return;
        effect.AccentEftId = accent;
        effect.Path.clear();
        effect.TotalFrame = 24;
        effect.TotalEffectFrame = 24;
        effect.Tint = {255, 255, 255, 100};
        effect.VisualOnly = 1;
        effect.VisualTeam = unit->team;
        bindings_.attackEffects.push_back(std::move(effect));
        return;
    }
    effect.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
    if (effect.WugongVfx)
    {
        effect.VisualEffectId = battleWugongEftId(*effect.WugongVfx, BattleVfxPhase::Cast);
        effect.Path.clear();
        effect.WugongPhase = BattleVfxPhase::Cast;
        effect.RenderDirection = event.velocity;
        effect.Pos = event.velocity * BattleQiHandReach;
        effect.TotalFrame = KysChess::isSignatureBattleEffect(effect.WugongVfx->flightEftId)
            ? effects.effectFrameCount(std::format("eft/eft{:03}", effect.VisualEffectId)) : 10;
        effect.VisualOnly = 1;
        effect.VisualTeam = unit->team;
        bindings_.attackEffects.push_back(std::move(effect));
        return;
    }
    effect.Tint = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.TotalEffectFrame = effects.effectFrameCount(effect.Path);
    effect.TotalFrame = event.durationFrames > 0 ? std::max(event.durationFrames, effect.TotalEffectFrame) : std::max(1, effect.TotalEffectFrame);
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

    // 同一目標短時間內的連擊共用數字；不重設壽命，避免持續受擊時文字不散。
    const auto recent = std::ranges::find_if(bindings_.textEffects, [&](const auto& text) {
        return text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0 && text.Frame <= 6;
    });
    const int damage = event.amount + (recent == bindings_.textEffects.end() ? 0 : recent->DamageAmount);
    const int size = BattleSceneFrameApplierDetail::damageTextSize(event.textSize, damage, unit->maxHp)
        + (event.criticalMultiplier > 0 ? 3 : 0);
    const auto alpha = BattleSceneFrameApplierDetail::damageTextAlpha(damage, unit->maxHp);
    if (recent != bindings_.textEffects.end())
    {
        recent->DamageAmount = damage;
        recent->Text = BattleSceneFrameApplierDetail::damageNumberText(damage);
        recent->Size = std::max(recent->Size, size);
        recent->color.a = alpha;
        return;
    }
    // 每名棋子最多保留兩個傷害數字，允許重疊，讓大傷害留在上層。
    int active{};
    for (const auto& text : bindings_.textEffects)
        if (text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0) ++active;
    if (active >= 2)
        bindings_.textEffects.erase(std::ranges::find_if(bindings_.textEffects, [&](const auto& text) {
            return text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0;
        }));

    BattleTextEffect effect;
    effect.DamageAmount = damage;
    effect.Text = BattleSceneFrameApplierDetail::damageNumberText(damage);
    effect.color = BattleSceneFrameApplierDetail::toSceneColor(event.color);
    effect.Pos = unit->position;
    effect.FollowUnitId = event.targetUnitId;
    effect.Size = size;
    effect.color.a = alpha;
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
    if (!existing && !event.meleeContact && event.skillId >= 0)
    {
        const int castId = effect.WugongVfx ? battleWugongEftId(*effect.WugongVfx, BattleVfxPhase::Cast)
            : event.visualEffectId;
        const bool hasRelease = std::ranges::any_of(bindings_.attackEffects, [&](const auto& active)
            { return active.FollowUnitId == event.sourceUnitId
                && active.Frame <= 1 && (effect.WugongVfx
                    ? active.WugongVfx && active.WugongPhase == BattleVfxPhase::Cast
                        && active.WugongVfx->family == effect.WugongVfx->family
                    : active.VisualEffectId == castId); });
        if (!hasRelease)
        {
            auto cue = event;
            cue.targetUnitId = event.sourceUnitId;
            cue.effectId = event.visualEffectId;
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
    spawnContact(effect, event.targetUnitId, event.impactSceneShake > 0, effects);
}

template <class Effects>
void BattleSceneFrameApplier::spawnContact(const BattleAttackEffect& effect, int targetUnitId,
    bool strong, Effects& effects) const
{
    const auto profile = effect.WugongVfx.value_or(*battleWugongVfxProfile(
        battleWugongEftId(BattleVfxFamily::Palm, BattleVfxPhase::Flight)));
    const int impactId = battleWugongEftId(profile, BattleVfxPhase::Impact);
    // 同幀齊射命中同一人只合成一個接觸亮芯；傷害、彈道與貫穿結算仍各自保留。
    const bool existingContact = std::ranges::any_of(bindings_.attackEffects, [&](const auto& active)
    {
        if (active.FollowUnitId != targetUnitId || active.WugongPhase != BattleVfxPhase::Impact
            || active.Frame > 2) return false;
        return active.VisualEffectId == impactId;
    });
    if (existingContact) return;
    // 接觸閃光跟隨受擊者的胸口，貫穿彈體繼續飛行。
    BattleAttackEffect impact;
    impact.WugongPhase = BattleVfxPhase::Impact;
    impact.VisualEffectId = impactId;
    impact.WugongVfx = profile;
    impact.TotalEffectFrame = KysChess::isSignatureBattleEffect(profile.flightEftId)
        ? effects.effectFrameCount(std::format("eft/eft{:03}", impactId)) : strong ? 20 : 16;
    impact.TotalFrame = impact.TotalEffectFrame;
    impact.FollowUnitId = targetUnitId;
    impact.RenderDirection = effect.RenderDirection;
    impact.VisualTeam = effect.VisualTeam;
    impact.SourceUnitId = effect.SourceUnitId;
    impact.TargetUnitId = targetUnitId;
    impact.ImpactPosition = bindings_.units.requireRuntimeUnit(targetUnitId).motion.position;
    impact.ImpactFrames = BattleImpactLightFrames;
    impact.VisualOnly = 1;
    impact.Through = effect.Through;
    impact.Tint.a = 255;
    bindings_.attackEffects.push_back(std::move(impact));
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
    effect.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
    if (effect.WugongVfx)
    {
        effect.WugongPhase = event.meleeContact ? BattleVfxPhase::Strike : BattleVfxPhase::Flight;
        effect.VisualEffectId = battleWugongEftId(*effect.WugongVfx, effect.WugongPhase);
        if (event.meleeContact)
        {
            effect.HasLaunchPose = false;
            effect.Trail.clear();
        }
        effect.Path.clear();
        effect.TotalEffectFrame = 1;
        return;
    }
    const int visualEffectId = event.visualEffectId;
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
