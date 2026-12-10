#ifndef KYS_SRC_BATTLE_BATTLE_RUNTIME_ACTIONS_H
#define KYS_SRC_BATTLE_BATTLE_RUNTIME_ACTIONS_H

#include "BattleEffectAttackCastSystem.h"
#include "BattleCastSystem.h"

#include <string>
#include <vector>

namespace KysChess::Battle
{

struct BattleActionRulesConfig
{
    double blinkWeakTargetDefWeight = 0.0;
    int projectileBounceRange = 0;
};

struct BattleActionSkillSeed
{
    int id = -1;
    std::string name;
    int soundId = -1;
    int hurtType = 0;
    int magicType = -1;
    int visualEffectId = -1;
    int selectDistance = 1;
    int actProperty = 0;
    int magicPower = 0;
    BattleAttackForm attackForm = BattleAttackForm::Melee;
    int projectileSpeedPct = 100;
};

struct BattleActionPlanSeed
{
    bool hasEquippedSkill = false;
    BattleActionSkillSeed normalSkill;
    BattleActionSkillSeed ultimateSkill;
};

struct BattlePendingCastAction
{
    int targetUnitId = -1;
    BattleOperationType operationType = BattleOperationType::None;
    int castFrame{};
    Pointf dashVelocity;
    // Skill identity is held solely by effectCast.provenance.magicId; this snapshot retains only planning mechanics.
    BattleCastSkillState skillPlan;
    BattleCastStart effectCast{};
    BattleEffectCastPreparation effectPreparation;
    std::vector<EffectCommand> plannedAttackEffectCommands;
    EffectResourcesBeforeCastSnapshot effectResourcesBeforeCast;
};

class BattleRuntimeActions
{
public:
    BattleCastConfig castConfig;
    BattleCastGeometry castGeometry;
    BattleActionRulesConfig actionRules;
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RUNTIME_ACTIONS_H
