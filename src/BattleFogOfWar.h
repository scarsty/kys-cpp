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

struct BattleSurfaceLight
{
    Color diffuse{0, 0, 0, 255};
    Color scatter{0, 0, 0, 255};
};

// 僅供場景呈現使用；視野與光照不參與戰鬥模擬或目標選擇。
class BattleFogOfWar
{
public:
    void reset(int cells, float cellSize, std::vector<std::uint8_t> blockers);
    void update(std::span<const Pointf> allies, float sightRadius, std::span<const BattleFogLight> lights);
    void setLights(std::span<const BattleFogLight> lights);

    bool visible(Pointf position) const;
    float visibility(Pointf position) const;
    void writeTerrainShades(std::vector<Color>& shades) const;
    Color spriteLight(Pointf position, Color color, bool combatRevealed = false) const;
    BattleSurfaceLight surfaceLight(Pointf position, bool ground = false) const;
    bool hasLightInBounds(Pointf minimum, Pointf maximum, bool ground = false) const;
    int textureSize() const { return cells_ + 1; }
    float extent() const { return cells_ * cellSize_; }

private:
    Pointf nodePosition(int x, int y) const;
    bool blocked(int x, int y) const;
    bool lineOfSight(int x0, int y0, int x1, int y1) const;
    float sample(std::span<const float> values, Pointf position) const;
    struct PreparedLight
    {
        BattleFogLight light;
        float radiusSquared{};
        float inverseRadius{};
        int cellX{};
        int cellY{};
    };

    int cells_{ };
    float cellSize_{ };
    std::vector<std::uint8_t> blockers_;
    std::vector<float> visible_;
    std::vector<PreparedLight> lights_;
};
