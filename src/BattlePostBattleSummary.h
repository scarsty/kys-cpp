#ifndef KYS_SRC_BATTLE_POST_BATTLE_SUMMARY_H
#define KYS_SRC_BATTLE_POST_BATTLE_SUMMARY_H

#include "BattleUnitIdentity.h"
#include "battle/BattleOutcome.h"

#include <string>
#include <vector>

struct BattlePostBattleUnitSummary
{
    BattleUnitIdentity identity;
    int star = 1;
    int tier{};
    int chessInstanceId = -1;
    int hp = 0;
    int maxHp = 0;
    int attack = 0;
    int defence = 0;
    int speed = 0;
    int weaponId = -1;
    int armorId = -1;
    std::string skillNames;
    int hpRemaining = 0;
    int maxHpRemaining = 0;
    bool dead = false;
};

struct BattlePostBattleSummary
{
    std::vector<BattlePostBattleUnitSummary> allies;
    std::vector<BattlePostBattleUnitSummary> enemies;
    KysChess::Battle::BattleOutcome outcome = KysChess::Battle::BattleOutcome::InProgress;
    int battleResult = -1;
};

#endif // KYS_SRC_BATTLE_POST_BATTLE_SUMMARY_H
