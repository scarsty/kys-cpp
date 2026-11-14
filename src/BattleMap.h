#pragma once
#include "Types.h"

enum
{
    BATTLE_ROLE_COUNT = 4096,          //战场最大人数
    BATTLEMAP_SAVE_LAYER_COUNT = 2,    //数据文件存储地图数据层数
    BATTLEMAP_LAYER_COUNT = 8,         //战场需要地图层数
    BATTLEMAP_COORD_COUNT = 64,        //战场最大坐标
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
