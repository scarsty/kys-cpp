#ifndef KYS_SRC_BATTLE_UNIT_IDENTITY_H
#define KYS_SRC_BATTLE_UNIT_IDENTITY_H

#include <string>

struct BattleUnitIdentity
{
    int battleId = -1;
    int realRoleId = -1;
    int team = -1;
    int headId = -1;
    std::string name;
};

#endif // KYS_SRC_BATTLE_UNIT_IDENTITY_H
