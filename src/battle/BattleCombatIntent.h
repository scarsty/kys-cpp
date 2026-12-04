#pragma once

#include "BattleAttackForm.h"

#include <string>

namespace KysChess
{
struct ModifyCastAction;
}

namespace KysChess::Battle
{
inline constexpr int DefaultForcedRangedSelectDistance = 6;

struct BattleSkillDeliverySettings
{
    int attackAreaType{};
    int selectDistance{};
    int projectileSpeedPct{};
    BattleAttackForm rangedForm{};
    bool forceRanged{};
};

BattleSkillDeliverySettings battleSkillDeliverySettings(
    int area, int selectDistance, int projectileSpeedPct, BattleAttackForm rangedForm, const ModifyCastAction* rangeOverride);

struct BattleSkillState
{
    int id = -1;
    std::string name;
    BattleOperationType operation = BattleOperationType::None;
    int magicType = -1;
    double reach = 0.0;
    BattleAttackForm form = BattleAttackForm::Melee;
};

struct CombatIntentInput
{
    bool canStartAttack = false;
    bool hasEquippedSkill = false;
    bool ultimateReady = false;
    bool movementDashActive = false;
    bool dashAttackEnabled = false;
    bool blinkAttackEnabled = false;
    double targetDistance = 0.0;
    double meleeAttackReach = 0.0;
    double dashAttackReach = 0.0;
    BattleSkillState plannedSkill;
};

struct CombatIntent
{
    bool equipPlannedSkill = false;
    bool announceUltimate = false;
    bool startAttack = false;
    BattleOperationType operationType = BattleOperationType::None;
};

class BattleCombatIntentPlanner
{
public:
    CombatIntent select(const CombatIntentInput& input) const;
};

}  // namespace KysChess::Battle
