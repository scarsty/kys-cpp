#include "BattleRuntimeRules.h"

#include "BattleGeometry.h"

#include <array>
#include <cassert>

namespace KysChess::Battle
{
namespace
{

constexpr double MINIMUM_VECTOR_NORM = 0.0001;
constexpr int RESCUE_COUNTER_ATTACK_SKILL_ID = 1;
constexpr int ACTION_RECOVERY_FRAMES = 4;
constexpr int DASH_MOMENTUM_FRAMES = 5;
constexpr int MOVEMENT_DASH_COOLDOWN_FRAMES = 18;
constexpr int POST_DASH_SPREAD_FRAMES = 12;
constexpr int NORMAL_CAST_MP_DELTA = 5;
constexpr int CAST_FRAME_JITTER_RADIUS = 1;
constexpr int COOLDOWN_AFTER_CAST_PADDING = 2;
constexpr int MELEE_BASE_ATTACK_RATE_MILLI = 400;
constexpr int NON_MELEE_BASE_ATTACK_RATE_MILLI = 300;
constexpr int ATTACK_RATE_MILLI_PER_STAT = 4;
constexpr int DASH_BASE_COOLDOWN_FRAMES = 45;
constexpr int MINIMUM_ATTACK_SPEED_FACTOR_PCT = 50;
constexpr int MAXIMUM_ATTACK_SPEED_FACTOR_PCT = 300;
constexpr int MELEE_HIT_TOTAL_FRAME = 10;
constexpr int STRENGTHENED_MELEE_TOTAL_FRAME = 30;
constexpr double STRENGTHENED_MELEE_SELECT_DISTANCE_DIVISOR = 2.0;
constexpr int DASH_HIT_TOTAL_FRAME = 30;
constexpr double DASH_HIT_POSITION_SPACING = 2.0;
constexpr int DASH_HIT_FRAME_STEP = 3;
constexpr std::array<int, 3> DEFAULT_CAST_FRAMES = { 25, 20, 25 };
constexpr double MAX_EFFECTIVE_BATTLE_REACH = 480.0;
constexpr double BLINK_WEAK_TARGET_DEF_WEIGHT = 4.0;
constexpr int PROJECTILE_BOUNCE_RANGE = 90;

BattleCastConfig makeHadesBattleCastConfig(const BattleAttackTagConfig::Melee& melee)
{
    BattleCastConfig config;
    config.castFrames = DEFAULT_CAST_FRAMES;
    config.recoveryFrames = {
        ACTION_RECOVERY_FRAMES,
        ACTION_RECOVERY_FRAMES,
        DASH_MOMENTUM_FRAMES,
    };
    config.castFrameJitterRadius = CAST_FRAME_JITTER_RADIUS;
    config.minimumCooldownAfterCastPadding = COOLDOWN_AFTER_CAST_PADDING;
    config.meleeBaseAttackRateMilli = MELEE_BASE_ATTACK_RATE_MILLI;
    config.nonMeleeBaseAttackRateMilli = NON_MELEE_BASE_ATTACK_RATE_MILLI;
    config.attackRateMilliPerStat = ATTACK_RATE_MILLI_PER_STAT;
    config.dashBaseCooldownFrames = DASH_BASE_COOLDOWN_FRAMES;
    config.minimumAttackSpeedFactorPct = MINIMUM_ATTACK_SPEED_FACTOR_PCT;
    config.maximumAttackSpeedFactorPct = MAXIMUM_ATTACK_SPEED_FACTOR_PCT;
    config.normalCastMpDelta = NORMAL_CAST_MP_DELTA;
    config.minimumFacingNorm = MINIMUM_VECTOR_NORM;
    config.meleeHitTotalFrame = MELEE_HIT_TOTAL_FRAME;
    config.strengthenedMeleeTotalFrame = STRENGTHENED_MELEE_TOTAL_FRAME;
    config.strengthenedMeleeSelectDistanceDivisor = STRENGTHENED_MELEE_SELECT_DISTANCE_DIVISOR;
    config.strengthenedMeleeStrengthPct = melee.strengthenedStrengthPct;
    config.dashHitTotalFrame = DASH_HIT_TOTAL_FRAME;
    config.strengthenedMeleeOperationCountThreshold = melee.strengthenedInterval - 1;
    return config;
}

BattleCastGeometry makeHadesBattleCastGeometry(
    double tileWidth,
    double projectileSpeed,
    double meleeAttackEffectOffset,
    double meleeAttackHitRadius,
    const BattleAttackTagConfig::Ranged& ranged)
{
    BattleCastGeometry geometry;
    geometry.meleeAttackEffectOffset = meleeAttackEffectOffset;
    geometry.projectileSpeed = projectileSpeed;
    geometry.projectileSpawnOffset = tileWidth * 2.0;
    geometry.projectileBaseTravel = ranged.baseTravelPixels;
    geometry.projectileTravelPerSelectDistance = ranged.travelPerTilePixels;
    geometry.dashHitPositionSpacing = DASH_HIT_POSITION_SPACING;
    geometry.dashVelocityMagnitude = meleeAttackHitRadius / DASH_MOMENTUM_FRAMES;
    geometry.dashHitFrameStep = DASH_HIT_FRAME_STEP;
    return geometry;
}

}  // namespace

BattleRuntimeRulesConfig makeHadesBattleRuntimeRules(double tileWidth, int coordCount,
    const BattleAttackTagConfig& attackTags)
{
    assert(tileWidth > 0.0);
    assert(coordCount > 0);

    const double meleeAttackEffectOffset = tileWidth * 2.0;
    const double meleeAttackHitRadius = tileWidth * 2.0;
    const double projectileSpeed = tileWidth / 3.0 * 0.9;

    BattleRuntimeRulesConfig rules;
    rules.gridTransform = { tileWidth, coordCount };
    rules.attackTags = attackTags;

    BattleMovementGeometry movementGeometry;
    movementGeometry.tileWidth = tileWidth;
    movementGeometry.maxRangedReach = MAX_EFFECTIVE_BATTLE_REACH;
    movementGeometry.dashFrames = DASH_MOMENTUM_FRAMES;
    movementGeometry.dashCooldownFrames = MOVEMENT_DASH_COOLDOWN_FRAMES;
    movementGeometry.meleeAttackEffectOffset = meleeAttackEffectOffset;
    movementGeometry.meleeAttackHitRadius = meleeAttackHitRadius;
    rules.movementConfig = BattleGeometry(movementGeometry).movementConfig();

    rules.rescueExecuteUnattendedRadius = tileWidth * 3.0;
    rules.meleeAttackHitRadius = meleeAttackHitRadius;
    rules.rescueCounterAttack.skillId = RESCUE_COUNTER_ATTACK_SKILL_ID;
    rules.rescueCounterAttack.visualEffectId = 11;
    rules.rescueCounterAttack.projectileSpeed = projectileSpeed;
    rules.rescueCounterAttack.meleeAttackEffectOffset = meleeAttackEffectOffset;
    rules.rescueCounterAttack.minimumTotalFrames = 20;
    rules.rescueCounterAttack.totalFramePadding = 15;

    rules.castConfig = makeHadesBattleCastConfig(attackTags.melee);
    rules.castGeometry = makeHadesBattleCastGeometry(tileWidth, projectileSpeed, meleeAttackEffectOffset, meleeAttackHitRadius, attackTags.ranged);
    rules.movementPhysicsConfig.postDashSpreadFrames = POST_DASH_SPREAD_FRAMES;

    rules.action.blinkWeakTargetDefWeight = BLINK_WEAK_TARGET_DEF_WEIGHT;
    rules.action.projectileBounceRange = PROJECTILE_BOUNCE_RANGE;

    rules.projectileFollowUps.projectileSpeed = projectileSpeed;
    rules.projectileFollowUps.minimumProjectileFrames = 20;
    rules.projectileFollowUps.nearbyProjectileFramePadding = 18;
    rules.projectileFollowUps.areaProjectileFramePadding = 15;
    rules.projectileFollowUps.areaSpawnDistance = tileWidth * 1.5;

    rules.movementCollisionWorld.tileWidth = tileWidth;
    rules.movementCollisionWorld.coordCount = coordCount;
    rules.movementCollisionWorld.defaultSeparationDistance = tileWidth * 1.5;
    return rules;
}

}  // namespace KysChess::Battle
