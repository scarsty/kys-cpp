#ifndef KYS_SRC_BATTLE_SCENE_FRAME_APPLIER_H
#define KYS_SRC_BATTLE_SCENE_FRAME_APPLIER_H

#include "BattlePlaybackPacing.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneCamera.h"
#include "BattleSceneRenderMath.h"
#include "BattleSceneUnitStore.h"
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
#include <vector>

class BattleSceneFrameEffects
{
public:
    virtual ~BattleSceneFrameEffects() = default;
    virtual void playEffectSound(int effectSoundId) = 0;
    virtual void playAttackSound(int attackSoundId) = 0;
    virtual void rumble(int lowFrequency, int highFrequency, int durationMs) = 0;
};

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
    };

    explicit BattleSceneFrameApplier(Bindings bindings);

    void apply(
        const KysChess::Battle::BattlePresentationFrame& frame,
        BattleSceneFrameEffects& effects,
        BattleSceneCameraBounds cameraBounds,
        bool manualCameraEnabled) const;

private:
    struct UnitView
    {
        Pointf position;
        int team = -1;
        int maxHp = 0;
    };

    void applyDamageAndLifecycleEffects(
        const KysChess::Battle::BattlePresentationFrame& frame,
        BattleSceneCameraBounds cameraBounds,
        bool manualCameraEnabled) const;
    void applyVisualEvent(const KysChess::Battle::BattleVisualEvent& event) const;
    void applyImpactEvent(const KysChess::Battle::BattleVisualEvent& event, BattleSceneFrameEffects& effects) const;
    void spawnFloatingText(const KysChess::Battle::BattleVisualEvent& event) const;
    void spawnRoleEffect(const KysChess::Battle::BattleVisualEvent& event) const;
    void spawnRoleAttackEcho(const KysChess::Battle::BattleVisualEvent& event) const;
    void spawnDamageNumber(const KysChess::Battle::BattleVisualEvent& event) const;
    void spawnProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void moveProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void impactProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void spawnContact(const BattleAttackEffect& projectile, int targetUnitId, bool strong) const;
    void expireProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void dissipateProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void bounceProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void applyFrameEffects(const KysChess::Battle::BattlePresentationFrame& frame, BattleSceneFrameEffects& effects) const;

    const KysChess::Battle::BattleRuntimeUnit* resolveRuntimeUnit(int unitId) const;
    std::optional<UnitView> resolveUnitView(int unitId) const;
    int resolveVisualTeam(int unitId) const;
    BattleAttackEffect* findProjectile(int projectileAttackId) const;
    BattleAttackEffect& createProjectile(const KysChess::Battle::BattleVisualEvent& event) const;
    void applyProjectilePayload(BattleAttackEffect& effect, const KysChess::Battle::BattleVisualEvent& event) const;

    Bindings bindings_;
};

namespace BattleSceneFrameApplierDetail
{
inline constexpr int HURT_FLASH_DURATION = BattleSceneRenderMath::HurtFlashFrames;
inline constexpr int BLINK_SOUND_EFFECT_ID = 11;
inline constexpr int CAMERA_DEATH_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_BATTLE_END_ZOOM_FRAMES = 30;
inline constexpr int CAMERA_DEATH_SLOW_FRAMES = 10;

inline Pointf impactPosition(const KysChess::Battle::BattleVisualEvent& event, const BattleSceneUnitStore& units)
{
    // Chains hand off at the unit center. For other forms use the hit event
    // so the tip, burst, light and refraction share one world-space anchor.
    return event.attackForm == KysChess::Battle::BattleAttackForm::Chain
        ? units.requireRuntimeUnit(event.targetUnitId).motion.position : event.position;
}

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
        // Contact checks may finish on the cast frame, but the melee strike still plays out from hand to impact point.
        effect.TotalFrame = BattleMeleeStrikeFrames;
        return;
    }
    if (isBattleConductionLink(effect))
    {
        effect.TotalFrame = effect.Frame + BattleConductionFadeFrames;
        return;
    }
    effect.Frame = std::max(effect.Frame, effect.TotalFrame - fadeFrames);
}

}    // namespace BattleSceneFrameApplierDetail

#endif // KYS_SRC_BATTLE_SCENE_FRAME_APPLIER_H
