#ifndef KYS_SRC_BATTLE_BATTLE_PRESENTATION_H
#define KYS_SRC_BATTLE_BATTLE_PRESENTATION_H

#include "../Point.h"
#include "../ChessBattleEffectTypes.h"
#include "BattleAttackDelivery.h"

#include <cassert>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace KysChess::Battle
{

inline constexpr int BattlePresentationCurrentFrame = -1;

inline std::string criticalMultiplierLabel(int criticalMultiplier)
{
    assert(criticalMultiplier >= 100);

    if (criticalMultiplier % 100 == 0)
    {
        return std::format("x{}", criticalMultiplier / 100);
    }
    if (criticalMultiplier % 10 == 0)
    {
        return std::format("x{:.1f}", criticalMultiplier / 100.0);
    }
    return std::format("x{:.2f}", criticalMultiplier / 100.0);
}

struct BattlePresentationColor
{
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
    std::uint8_t a = 255;
};

enum class BattleLogEventType
{
    Damage,
    Heal,
    Status,
    UnitDied,
    BattleEnded,
};

enum class BattleLogCategory
{
    Status,
    Cast,
};

enum class BattleLogPerspective
{
    Targeted,
    SourceOnly,
};

enum class BattleLogTextTone
{
    Default,
    AllyName,
    EnemyName,
    SkillName,
    DamageValue,
    HealValue,
    ShieldValue,
    ResourceValue,
    DurationValue,
    FrameValue,
    FormulaValue,
    SystemAccent,
    Positive,
    Negative,
};

enum class BattleStatusSemanticId : std::int16_t
{
    None = -1,
    Hitstun = 1,
    Stun = 2,
    Poison = 3,
    Bleed = 4,
    MpBlocked = 6,
    BlockedByInvincible = 7,
    DeathPrevented = 9,
    ExecuteTriggered = 10,
    Knockback = 11,
    EnemyTopAttackDebuff = 12,
    EnemyTopDefenceDebuff = 20,
    MagicPointsDrained = 13,
    PoisonPayload = 14,
    BlockedByDualWield = 15,
    LethalRecoverySucceeded = 16,
    LethalRecoveryFailed = 17,
    RecoveryUltimateCommitted = 18,
    RecoveryUltimateSkipped = 19,
    TrueQi = 21,
    BattleSpirit = 22,
    AttributeModifier = 23,
    DamageModifier = 24,
    HealModifier = 25,
    ResourceChanged = 26,
    AreaCreated = 27,
    AreaRefreshed = 28,
    AreaRemoved = 29,
    StatusConsumed = 30,
    StatusRemoved = 31,
    DamageAbsorption = 32,
    DamageAbsorptionEnded = 33,
    AttackCopied = 34,
    FreeCast = 35,
    Revived = 36,
    FeignedDeathStarted = 37,
};

enum class BattleResourceSemanticId : std::int16_t
{
    None = -1,
    HitPoints = 1,
    MagicPoints = 2,
    Shield = 3,
    Cooldown = 4,
    Attack = 5,
    Invincibility = 6,
    StatusShield = 7,
    StaggerShield = 8,
    ControlImmunity = 9,
};

struct BattleLogTextSegment
{
    std::string text;
    BattleLogTextTone tone = BattleLogTextTone::Default;
    int durationFrames{};
};

enum class BattleVisualEventType
{
    FloatingText,
    RoleEffect,
    DamageNumber,
    CameraFocus,
    RoleAttackEcho,
    ProjectileSpawned,
    ProjectileMoved,
    ProjectileHit,
    ProjectileExpired,
    ProjectileTargetLost,
    ProjectileCleared,
    ProjectileBounced,
    PullContact,
};

struct BattleLogEvent
{
    BattleLogEventType type = BattleLogEventType::Status;
    int frame = BattlePresentationCurrentFrame;
    int sourceUnitId = -1;
    int targetUnitId = -1;
    int amount = 0;
    BattleLogCategory category = BattleLogCategory::Status;
    BattleLogPerspective perspective = BattleLogPerspective::Targeted;
    std::vector<BattleLogTextSegment> segments;
    std::string skillName;
    int secondaryAmount = 0;
    int previousAmount = 0;
    int newAmount = 0;
    int effectId = -1;
    int skillId = -1;
    BattleStatusSemanticId statusId = BattleStatusSemanticId::None;
    BattleResourceSemanticId resourceId = BattleResourceSemanticId::None;
    int semanticSourceTeam = -1;
    std::string semanticSourceKind;
    std::string semanticSourceName;
    int stackCount{};
    BattleDamageKind damageKind{};
    int visualEffectId = -1;
};

enum class BattleGameplayEventType : std::uint8_t
{
    CastStarted,
    AttackSpawned,
    ProjectileMoved,
    ProjectileHit,
    ProjectileExpired,
    ProjectileTargetLost,
    DamageApplied,
    StatusApplied,
    ResourceChanged,
    UnitDied,
    BattleEnded,
    ProjectileCleared,
    AttackMissed,
};

struct BattleGameplayEvent
{
    BattleGameplayEventType type = BattleGameplayEventType::StatusApplied;
    int frame = BattlePresentationCurrentFrame;
    int sourceUnitId = -1;
    int targetUnitId = -1;
    int amount = 0;
    int effectId = -1;
    Pointf position;
    std::string text;
    int skillId = -1;
    BattleStatusSemanticId statusId = BattleStatusSemanticId::None;
    BattleResourceSemanticId resourceId = BattleResourceSemanticId::None;
};

enum class BattleRoleEffectType : std::uint8_t
{
    Standard,
    StatusCue,
    GuardianCue,
    FireCue,
};

struct BattleVisualEvent
{
    BattleVisualEventType type = BattleVisualEventType::FloatingText;
    BattleRoleEffectType roleEffectType = BattleRoleEffectType::Standard;
    int frame = BattlePresentationCurrentFrame;
    int sourceUnitId = -1;
    int targetUnitId = -1;
    int amount = 0;
    int durationFrames = 0;
    int effectId = -1;
    int textSize = 0;
    int criticalMultiplier = 0;
    int textMotionType = 0;
    std::string text;
    std::string skillName;
    std::vector<BattleLogTextSegment> segments;
    BattlePresentationColor color;
    Pointf position;
    int visualEffectId = -1;
    Pointf velocity;
    int operationKind = -1;
    int animationActType = -1;
    int impactEffectSoundId = -1;
    int impactUnitShake = 0;
    int impactSceneShake = 0;
    bool impactRumble = false;
    bool through = false;
    int skillId = -1;
    int skillMagicType = -1;
    bool ultimateCast{};
    bool fixedWorldPosition{};
    bool bounceSpawn{};
    int jointCasterId = -1;
    float meleeSplashRadius{};
    float fanSlope = BattleAttackTagConfig{}.fan.slope;
    BattleAttackForm attackForm{};
    Pointf travelOrigin;
    Pointf travelTarget;
};

enum class BattleAreaVisualStyle : std::uint8_t
{
    Sand,
    ProtectiveWard,
    Fire,
};

struct BattleAreaPresentation
{
    int areaId = -1;
    int sourceUnitId = -1;
    int sourceTeam = -1;
    Pointf center;
    int radiusTiles{};
    double tileWidth{};
    BattleAreaVisualStyle style{};
    int createdFrame{};
    int expiresFrameExclusive{};
    int pulseIntervalFrames{};
};

struct BattleFrameRumbleEvent
{
    int lowFrequency{};
    int highFrequency{};
    int durationMs{};
};

struct BattlePresentationFrame
{
    int frame = 0;
    std::vector<BattleGameplayEvent> gameplayEvents;
    std::vector<BattleLogEvent> logEvents;
    std::vector<BattleVisualEvent> visualEvents;
    std::vector<BattleAreaPresentation> areas;
    std::vector<int> attackSoundIds;
    std::vector<BattleFrameRumbleEvent> rumbles;
    int blinkSoundCount{};
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_PRESENTATION_H
