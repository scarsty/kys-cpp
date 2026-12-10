#ifndef KYS_SRC_BATTLE_BATTLE_DAMAGE_QUEUE_H
#define KYS_SRC_BATTLE_BATTLE_DAMAGE_QUEUE_H

#include "BattleCastLifecycle.h"
#include "BattleDamageSystem.h"
#include "BattleEffectSystem.h"
#include "BattlePresentation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace KysChess::Battle
{

struct BattleDamagePresentationInput
{
    bool enabled = false;
    bool critical = false;
    int criticalMultiplier = 0;
    bool ultimate = false;
    bool executed = false;
    std::optional<EffectSourceBinding> damageSource;
    std::string skillName;
    int skillId = -1;
    std::vector<BattleLogTextSegment> segments;
    BattlePresentationColor normalDamageColor;
    BattlePresentationColor emphasizedDamageColor;
    BattlePresentationColor executeTextColor{ 255, 136, 48, 255 };
    int normalDamageTextSize = 0;
    int emphasizedDamageTextSize = 0;
    int executeTextSize = 0;
};

struct BattleDamagePresentationStyle
{
    BattlePresentationColor normalDamageColor;
    BattlePresentationColor emphasizedDamageColor;
    BattlePresentationColor executeTextColor{ 255, 136, 48, 255 };
    int normalDamageTextSize = 0;
    int emphasizedDamageTextSize = 0;
    int executeTextSize = 0;
};

struct BattlePendingDamageIntent
{
    BattleDamageRequest request;
    BattleDamagePresentationInput presentation;
    int executeThresholdPct{};
    bool canTriggerDefenderBlock = false;
    BattleAttackProvenance provenance;
    CastWorkToken delayedCastWork;
    EffectDamageOrigin effectOrigin = EffectEnvironmentDamageOrigin{};
    // When non-zero, completing this damage releases subsequent commands in the same effect action sequence.
    std::uint64_t effectCommandContinuationId{};
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_DAMAGE_QUEUE_H
