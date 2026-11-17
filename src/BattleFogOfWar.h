#pragma once

#include "Color.h"
#include "Point.h"

#include <cstdint>
#include <span>
#include <vector>

struct BattleFogLight
{
    Pointf position;
    float radius{ };
    Color color{255, 214, 150, 255};
    float strength = 1.0f;
    float actorStrength{};
};

inline constexpr float BattleActorLightRadius = 44.0f;

// 僅供場景呈現使用；視野與光照不參與戰鬥模擬或目標選擇。
class BattleFogOfWar
{
public:
    void reset(int cells, float cellSize, std::vector<std::uint8_t> blockers);
    void update(std::span<const Pointf> allies, float sightRadius, std::span<const BattleFogLight> lights);
    void setLights(std::span<const BattleFogLight> lights);

    bool visible(Pointf position) const;
    float visibility(Pointf position) const;
    Color terrainShade(Pointf position) const;
    Color lightGlow(Pointf position) const;
    Color spriteLight(Pointf position, Color color, bool combatRevealed = false) const;
    Color spriteGlow(Pointf position) const;
    bool hasActorLights() const;
    int textureSize() const { return cells_ + 1; }
    float extent() const { return cells_ * cellSize_; }
    Pointf nodePosition(int x, int y) const;

private:
    bool blocked(int x, int y) const;
    bool lineOfSight(int x0, int y0, int x1, int y1) const;
    float sample(std::span<const float> values, Pointf position) const;
    float lightStrength(const BattleFogLight& light, Pointf position) const;
    bool lightReaches(const BattleFogLight& light, Pointf position) const;

    int cells_{ };
    float cellSize_{ };
    std::vector<std::uint8_t> blockers_;
    std::vector<float> visible_;
    std::vector<BattleFogLight> lights_;
};
