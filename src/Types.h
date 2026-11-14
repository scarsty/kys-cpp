#pragma once
#include "Point.h"
#include <cstdint>
#include <string>
#include <vector>

using MAP_INT = int16_t;

template <typename T>
struct MapSquare
{
    MapSquare() { }

    MapSquare(int size) :
        MapSquare() { resize(size); }

    ~MapSquare()
    {
        if (data_)
        {
            delete[] data_;
        }
    }

    //不会保留原始数据
    void resize(int x)
    {
        if (data_)
        {
            delete[] data_;
        }
        data_ = new T[x * x];
        line_ = x;
    }

    T& data(int x, int y) { return data_[x + line_ * y]; }

    T& data(int x) { return data_[x]; }

    int size() { return line_; }

    int squareSize() { return line_ * line_; }

    void setAll(T v)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            data_[i] = v;
        }
    }

    void copyTo(MapSquare* ms)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            ms->data_[i] = data_[i];
        }
    }

    void copyFrom(MapSquare* ms)
    {
        for (int i = 0; i < squareSize(); i++)
        {
            data_[i] = ms->data_[i];
        }
    }

private:
    T* data_ = nullptr;
    int line_ = 0;
};

using MapSquareInt = MapSquare<MAP_INT>;

enum
{
    SUBMAP_COORD_COUNT = 64,
    SUBMAP_LAYER_COUNT = 6,
    MAINMAP_COORD_COUNT = 480,
    SUBMAP_EVENT_COUNT = 200,    //单场景最大事件数
    TEAMMATE_COUNT = 6,          //最大队伍人员数
};

enum
{
    ROLE_MAGIC_COUNT = 6,    // 2 per star tier (1★: 0-1, 2★: 2-3, 3★: 4-5)
    SLOTS_PER_STAR = 2,
};

//成员函数若是开头大写，并且无下划线，则可以直接访问并修改

//存档中的角色数据 — Chess Mod: persisted base template (no leveling/equipment/inventory)
struct RoleSave
{
public:
    int ID = 0;
    int HeadID = 0;
    int Cost = -1;
    int Sexual = 0;    //性别 0-男 1-女 2-其他
    int MaxHP = 0;
    int MPType = 0, MaxMP = 0;
    int Attack = 0, Speed = 0, Defence = 0;
    int Medicine = 0, UsePoison = 0, Detoxification = 0, AntiPoison = 0;
    int Fist = 0, Sword = 0, Knife = 0, Unusual = 0, HiddenWeapon = 0;
    int Knowledge = 0, Morality = 0;
    int AttackWithPoison = 0, AttackTwice = 0;
    int Fame = 0, IQ = 0;
    // 6 magic slots, 2 per star tier: [0-1]=1★, [2-3]=2★, [4-5]=3★
    int MagicID[ROLE_MAGIC_COUNT] = { };
    int MagicPower[ROLE_MAGIC_COUNT] = { };    // direct power value per slot
    std::string Name, Nick;

    static int normalizeMagicStar(int stars)
    {
        int maxStar = ROLE_MAGIC_COUNT / SLOTS_PER_STAR;
        if (stars < 1)
        {
            return 1;
        }
        if (stars > maxStar)
        {
            return maxStar;
        }
        return stars;
    }

    static int getMagicSlotStart(int stars)
    {
        return (normalizeMagicStar(stars) - 1) * SLOTS_PER_STAR;
    }

    static int getMagicSlotEnd(int stars)
    {
        int end = getMagicSlotStart(stars) + SLOTS_PER_STAR;
        return end > ROLE_MAGIC_COUNT ? ROLE_MAGIC_COUNT : end;
    }

    // Helper: how many magic slots available at a given star level
    static int getAvailableMagicSlots(int stars) { return (stars * 2 < ROLE_MAGIC_COUNT) ? stars * 2 : ROLE_MAGIC_COUNT; }
};

//存档中的武学数据 — Chess Mod: single values, no level arrays
struct MagicSave
{
    int ID = 0;
    int SoundID = 0;
    int MagicType = 0;    //1-拳，2-剑，3-刀，4-特殊
    int EffectID = 0;
    int HurtType = 0;          //0-普通，1-吸取MP
    int AttackAreaType = 0;    //0-点，1-线，2-十字，3-面
    int NeedMP = 0, WithPoison = 0;
    int SelectDistance = 0;    // move range
    int AttackDistance = 0;    // AoE size
    int AddMP = 0;             // MP gain on use
    int HurtMP = 0;            // MP damage (HurtType=1)
    std::string Name;
};

//存档中的子场景数据
//约定：Scene表示游戏中运行的某个Element实例，而Map表示存储的数据
struct SubMapInfoSave
{
    int ID;
    int ExitMusic, EntranceMusic;
    int JumpSubMap, EntranceCondition;
    int MainEntranceX1, MainEntranceY1, MainEntranceX2, MainEntranceY2;
    int EntranceX, EntranceY;
    int ExitX[3], ExitY[3];
    int JumpX, JumpY, JumpReturnX, JumpReturnY;
    std::string Name;
};

//场景事件数据
struct SubMapEvent
{
    //event1为主动触发，event2为物品触发，event3为经过触发
    MAP_INT CannotWalk, Index, Event1, Event2, Event3, CurrentPic, EndPic, BeginPic, PicDelay;

public:
    MAP_INT X() const { return X_; }

    MAP_INT Y() const { return Y_; }

private:
    MAP_INT X_, Y_;
};

//实际的场景数据
struct SubMapInfo : public SubMapInfoSave
{
public:
    MAP_INT& LayerData(int layer, int x, int y)
    {
        return layer_data_[layer][x + y * SUBMAP_COORD_COUNT];
    }

    MAP_INT& Earth(int x, int y)
    {
        return LayerData(0, x, y);
    }

    MAP_INT& Building(int x, int y)
    {
        return LayerData(1, x, y);
    }

    MAP_INT& Decoration(int x, int y)
    {
        return LayerData(2, x, y);
    }

    MAP_INT& EventIndex(int x, int y)
    {
        return LayerData(3, x, y);
    }

    MAP_INT& BuildingHeight(int x, int y)
    {
        return LayerData(4, x, y);
    }

    MAP_INT& DecorationHeight(int x, int y)
    {
        return LayerData(5, x, y);
    }

    SubMapEvent* Event(int x, int y)
    {
        int i = EventIndex(x, y);
        return Event(i);
    }

    SubMapEvent* Event(int i)
    {
        if (i < 0 || i >= SUBMAP_EVENT_COUNT)
        {
            return nullptr;
        }
        return &events_[i];
    }

private:
    MAP_INT layer_data_[SUBMAP_LAYER_COUNT][SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT];
    SubMapEvent events_[SUBMAP_EVENT_COUNT];
};
