#ifndef KYS_SRC_BATTLE_AIR_TEARING_H
#define KYS_SRC_BATTLE_AIR_TEARING_H

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <SDL3/SDL_rect.h>
#include <memory_resource>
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

struct BattleAirTearingMesh
{
    std::vector<SDL_FPoint> destination;
    std::vector<SDL_FPoint> uv;
    std::vector<int> indices;

    void reserve();
    bool build(SDL_FPoint canvas, std::span<const BattleAirTearingRing> rings,
        std::pmr::memory_resource* frameMemory);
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

#endif // KYS_SRC_BATTLE_AIR_TEARING_H
