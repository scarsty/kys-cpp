#pragma once

#include "BattleWugongVfx.h"

#include <span>
#include <vector>

inline constexpr int BattleGroundSlamDurationFrames = 26;

struct BattleGroundSlamWave
{
    Pointf position;
    int attackId = -1;
    int sourceUnitId = -1;
    int targetUnitId = -1;
    int ageFrames{};
    float radius{};
    bool ultimate{};
    KysChess::Battle::BattlePresentationColor color;
};

class BattleGroundSlam
{
public:
    void clear();
    void advance();
    void addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position);
    std::span<const BattleGroundSlamWave> waves() const { return waves_; }

    // 世界座標的中空壓力弧與低矮風絲，兩種視角及預覽共用。
    static BattleVfxGeometry geometry(const BattleGroundSlamWave& wave);

private:
    std::vector<BattleGroundSlamWave> waves_;
};
