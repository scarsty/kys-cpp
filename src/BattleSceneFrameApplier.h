#pragma once

#include "BattlePlaybackPacing.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneCamera.h"
#include "BattleScenePresentationConstants.h"
#include "BattleSceneUnitStore.h"
#include "BattleSceneRenderMath.h"
#include "BattleStatusVfx.h"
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
inline constexpr int HURT_FLASH_DURATION = BattleSceneRenderMath::HurtFlashFrames;
inline constexpr int BLINK_SOUND_EFFECT_ID = 11;
inline constexpr int CAMERA_DEATH_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_BATTLE_END_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_DEATH_SLOW_FRAMES = 10;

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
    if (criticalMultiplier == 0) return std::to_string(-damage);
    return std::format("-{} ({})", damage, KysChess::Battle::criticalMultiplierLabel(criticalMultiplier));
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
    if (effect.WugongPhase == BattleVfxPhase::Strike)
    {
        // 接觸判定可在出手當幀結束，仍須播完從手部到命中點的短擊。
        effect.TotalFrame = BattleMeleeStrikeFrames;
        return;
    }
    if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Chain
        && effect.WugongPhase == BattleVfxPhase::Flight)
    {
        effect.TotalFrame = BattleConductionLinkFrames;
        return;
    }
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
        // 起手及護罩不附著屍體；命中已固定在接觸位置，保留完整收尾。
        std::erase_if(bindings_.attackEffects, [unitId](const auto& effect)
            { return effect.FollowUnitId == unitId; });
        bindings_.hurtFlashTimers.erase(unitId);
    }
    if (std::ranges::any_of(frame.gameplayEvents, [](const auto& event)
        { return event.type == KysChess::Battle::BattleGameplayEventType::BattleEnded; }))
    {
        // 保留最後的接觸與定點招式，清除飛行、起手及附著提示，不延續新的攻擊。
        std::erase_if(bindings_.attackEffects, [](const auto& effect) {
            return effect.FollowUnitId >= 0 || (effect.WugongPhase != BattleVfxPhase::Impact
                && effect.WugongPhase != BattleVfxPhase::Strike);
        });
        bindings_.roleEchoEffects.clear();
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
                        battleWugongEftId(BattleVfxFamily::Eft241, BattleVfxPhase::Flight));
                if (hit->sourceUnitId >= 0)
                    contact.RenderDirection = bindings_.units.requireRuntimeUnit(unitId).motion.position
                        - bindings_.units.requireRuntimeUnit(hit->sourceUnitId).motion.position;
                contact.ImpactPosition = bindings_.units.requireRuntimeUnit(unitId).motion.position;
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
        bindings_.playbackPacing.startBattleEnd();
        bindings_.cameraShakeUpdatesRemaining = 6;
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
        spawnContact(bell, event.targetUnitId, true, effects);
        break;
    }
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
    // 角色回饋由狀態呈現層統一播放，與格擋一樣保留完整動畫及角色錨點。
    if (BattleStatusVfx::handlesRoleEffect(event)) return;
    auto unit = resolveUnitView(event.targetUnitId);
    assert(unit);

    BattleAttackEffect effect;
    effect.FollowUnitId = event.fixedWorldPosition ? -1 : event.targetUnitId;
    effect.SourceUnitId = event.sourceUnitId;
    effect.TargetUnitId = event.targetUnitId;
    effect.Pos = event.fixedWorldPosition ? event.position : Pointf{0.0f, 0.0f, ROLE_STATUS_EFT_Z_OFFSET};
    effect.VisualEffectId = event.effectId;
    effect.Path = std::format("eft/eft{:03}", effect.VisualEffectId);
    effect.AttackForm = event.attackForm;
    effect.RoleEffectType = event.roleEffectType;
    effect.UltimateCast = event.ultimateCast;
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
    // 普通傷害維持一組；重大傷害或暴擊容許第二組，仍可彼此重疊。
    const bool hasCritical = std::ranges::any_of(bindings_.textEffects, [&](const auto& text) {
        return text.FollowUnitId == event.targetUnitId && text.CriticalMultiplier > 0;
    });
    const int maximum = event.criticalMultiplier > 0 || hasCritical || damage >= unit->maxHp / 5 ? 2 : 1;
    int active{};
    for (const auto& text : bindings_.textEffects)
        if (text.FollowUnitId == event.targetUnitId && text.DamageAmount > 0) ++active;
    for (; active >= maximum; --active)
    {
        // 先替換普通數字，避免後續普通命中立刻抹去暴擊倍率。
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

template <class Effects>
void BattleSceneFrameApplier::spawnProjectile(
    const KysChess::Battle::BattleVisualEvent& event,
    Effects& effects) const
{
    auto* existing = findProjectile(event.effectId);
    auto& effect = existing ? *existing : createProjectile(event);
    applyProjectilePayload(effect, event, effects);
    if (!existing && event.attackForm != KysChess::Battle::BattleAttackForm::Melee && event.skillId >= 0)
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
    // 遠程命中檢查整段移動；快速彈的幀末位置可能已越過受擊者。
    effect.ImpactPosition = event.attackForm == KysChess::Battle::BattleAttackForm::Ranged
        ? bindings_.units.requireRuntimeUnit(event.targetUnitId).motion.position : event.position;
    effect.ImpactFrames = BattleImpactLightFrames;
    if (event.jointCasterId >= 0)
        effect.CrossCutDirection = effect.ImpactPosition - bindings_.units.requireRuntimeUnit(event.jointCasterId).motion.position;
    if (!effect.Through)
    {
        BattleSceneFrameApplierDetail::finishProjectile(effect, 3);
    }
    spawnContact(effect, event.targetUnitId, event.ultimateCast || event.impactSceneShake > 0, effects);
}

template <class Effects>
void BattleSceneFrameApplier::spawnContact(const BattleAttackEffect& effect, int targetUnitId,
    bool strong, Effects& effects) const
{
    const auto profile = effect.WugongVfx.value_or(*battleWugongVfxProfile(
        battleWugongEftId(BattleVfxFamily::Eft241, BattleVfxPhase::Flight)));
    const int impactId = battleWugongEftId(profile, BattleVfxPhase::Impact);
    // 同一落點短時間共用一個主接觸，即使不同武功命中亦不疊滿身體。
    auto existingContact = std::ranges::find_if(bindings_.attackEffects, [&](const auto& active)
    {
        if (active.TargetUnitId != targetUnitId || active.WugongPhase != BattleVfxPhase::Impact) return false;
        return (active.Pos - effect.ImpactPosition).norm() <= 48;
    });
    const bool sameVolley = existingContact != bindings_.attackEffects.end() && existingContact->Frame < 6;
    const bool accented = effect.TautCord || effect.CrossCutDirection.has_value();
    if (sameVolley && (existingContact->TautCord || existingContact->CrossCutDirection
        || (!accented && (!strong || existingContact->UltimateCast)))) return;
    // 接觸閃光固定於命中當下的位置，受擊者及屍體移動不會把它帶走。
    BattleAttackEffect impact;
    impact.AttackForm = effect.AttackForm;
    impact.WugongPhase = BattleVfxPhase::Impact;
    impact.VisualEffectId = impactId;
    impact.WugongVfx = profile;
    impact.TotalEffectFrame = effects.effectFrameCount(std::format("eft/eft{:03}", impactId));
    impact.TotalFrame = strong ? 14 : 8;
    if (effect.VisualAttackId >= 0 && effect.AttackForm == KysChess::Battle::BattleAttackForm::Ranged
        && !KysChess::isSignatureBattleEffect(profile.flightEftId))
        impact.TotalFrame = std::max(impact.TotalFrame, impact.TotalEffectFrame);
    else if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Melee && profile.flightEftId == KysChess::EFT_PALM_PROJECTILE)
        impact.TotalFrame = strong ? 16 : 14;
    else if (!strong && KysChess::isSignatureBattleEffect(profile.flightEftId))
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
    impact.VisualOnly = 1;
    impact.Through = effect.Through;
    impact.UltimateCast = strong;
    impact.Tint.a = 255;
    if (existingContact == bindings_.attackEffects.end()) bindings_.attackEffects.push_back(std::move(impact));
    else
    {
        // 絕招可提升普通提示，但不把動畫倒回第一幀。
        if (sameVolley && !accented) impact.Frame = existingContact->Frame;
        *existingContact = std::move(impact);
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
    BattleSceneFrameApplierDetail::finishProjectile(effect, 3);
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
    effect.UltimateCast = event.ultimateCast;
    effect.AttackForm = event.attackForm;
    effect.TravelOrigin = event.travelOrigin;
    effect.TravelTarget = event.travelTarget;
    effect.Pos = event.position;
    effect.Velocity = event.velocity;
    if (event.velocity.norm() > 0.01f) effect.RenderDirection = event.velocity;
    else if (event.skillId >= 0 && effect.RenderDirection.norm() == 0.0f)
        effect.RenderDirection = bindings_.units.requireRuntimeUnit(event.sourceUnitId).motion.facing;
    effect.TotalFrame = std::max(1, event.durationFrames);
    if (effect.AttackForm == KysChess::Battle::BattleAttackForm::Chain)
    {
        effect.HasLaunchPose = false;
        effect.TotalFrame = std::max(BattleConductionLinkFrames, effect.TotalFrame);
        effect.Trail.clear();
    }
    effect.WugongVfx = battleWugongVfxProfile(event.visualEffectId);
    if (effect.WugongVfx)
    {
        effect.WugongPhase = event.attackForm == KysChess::Battle::BattleAttackForm::Melee ? BattleVfxPhase::Strike : BattleVfxPhase::Flight;
        effect.VisualEffectId = battleWugongEftId(*effect.WugongVfx, effect.WugongPhase);
        if (event.attackForm == KysChess::Battle::BattleAttackForm::Melee)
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
