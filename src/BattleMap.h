#ifndef KYS_SRC_BATTLE_MAP_H
#define KYS_SRC_BATTLE_MAP_H

#include "Types.h"

enum
{
    BATTLE_ROLE_COUNT = 4096,          // Maximum number of units on the battlefield
    BATTLEMAP_SAVE_LAYER_COUNT = 2,    // Number of map data layers stored in data files
    BATTLEMAP_LAYER_COUNT = 8,         // Number of map layers required for the battlefield
    BATTLEMAP_COORD_COUNT = 64,        // Maximum battlefield coordinate
    BATTLE_ENEMY_COUNT = 20,
};

struct BattleInfo
{
    MAP_INT ID;
    char Name[10];
    MAP_INT BattleFieldID, Exp, Music;
    MAP_INT TeamMate[TEAMMATE_COUNT], AutoTeamMate[TEAMMATE_COUNT], TeamMateX[TEAMMATE_COUNT], TeamMateY[TEAMMATE_COUNT];
    MAP_INT Enemy[BATTLE_ENEMY_COUNT], EnemyX[BATTLE_ENEMY_COUNT], EnemyY[BATTLE_ENEMY_COUNT];
};

#endif // KYS_SRC_BATTLE_MAP_H
