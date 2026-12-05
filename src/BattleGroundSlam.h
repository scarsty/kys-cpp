#pragma once

#include "BattleWugongVfx.h"

#include <span>
#include <vector>

inline constexpr int BattleGroundSlamDurationFrames = 20;

struct BattleGroundSlamWave
{
    Pointf position;
    int attackId = -1;
    int sourceUnitId = -1;
    int targetUnitId = -1;
    int ageFrames{};
    float radius{};
    bool ultimate{};
    BattleCommonVfx clip{};
    int durationFrames{};
    KysChess::Battle::BattlePresentationColor color;
};

class BattleGroundSlam
{
public:
    void clear();
    void advance();
    void addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position);
    std::span<const BattleGroundSlamWave> waves() const { return waves_; }

    static BattleVfxSprite sprite(const BattleGroundSlamWave& wave);

private:
    std::vector<BattleGroundSlamWave> waves_;
};
