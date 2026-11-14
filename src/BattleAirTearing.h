#pragma once

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <span>
#include <vector>

struct BattleAirTearingWave
{
    Pointf position;
    int targetUnitId = -1;
    int ageFrames{};
    int durationFrames{};
    float maxRadius{};
    float strength{};
};

struct BattleAirTearingRing
{
    Pointf center;
    float radius{};
    float width{};
    float strength{};
};

class BattleAirTearing
{
public:
    void clear();
    void advance();
    void addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position);
    std::span<const BattleAirTearingWave> waves() const { return waves_; }

    static BattleAirTearingRing project(
        const BattleAirTearingWave& wave, Pointf center, float worldToScreenScale);
    static Pointf sourceSample(
        Pointf destination, Pointf canvas, std::span<const BattleAirTearingRing> rings);

private:
    std::vector<BattleAirTearingWave> waves_;
};
