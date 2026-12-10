#ifndef KYS_SRC_BATTLE_FOG_OF_WAR_H
#define KYS_SRC_BATTLE_FOG_OF_WAR_H

#include "Color.h"
#include "Point.h"

#include <cstddef>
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

// Presentation only; vision and lighting never affect battle simulation or target selection.
class BattleFogOfWar
{
public:
    class ActorLightColumn
    {
    public:
        bool empty() const { return lights_.empty(); }
        BattleSurfaceLight sample(float z) const;

    private:
        friend class BattleFogOfWar;
        struct Light
        {
            float z;
            float horizontalDistanceSquared;
            float radiusSquared;
            float inverseRadius;
            float strength;
            Color color;
        };
        std::vector<Light> lights_;
    };

    void reset(int cells, float cellSize, std::vector<std::uint8_t> blockers);
    bool updateVisibility(std::span<const Pointf> allies, float sightRadius, float positionTolerance = 0.0f);
    void setLights(std::span<const BattleFogLight> lights);
    bool hasLights() const { return !lights_.empty(); }

    bool visible(Pointf position) const;
    float visibility(Pointf position) const;
    void writeTerrainShades(std::vector<Color>& shades) const;
    Color spriteLight(Pointf position, Color color, bool combatRevealed = false) const;
    BattleSurfaceLight surfaceLight(Pointf position, bool ground = false) const;
    void prepareActorLightColumn(float x, float y, float minZ, float maxZ, ActorLightColumn& column) const;
    bool hasLightInBounds(Pointf minimum, Pointf maximum, bool ground = false) const;
    int textureSize() const { return cells_ + 1; }
    float extent() const { return cells_ * cellSize_; }

private:
    Pointf nodePosition(int x, int y) const;
    bool blocked(int x, int y) const;
    bool lineOfSight(int x0, int y0, int x1, int y1) const;
    bool traceLineOfSight(int x0, int y0, int x1, int y1) const;
    float sample(std::span<const float> values, Pointf position) const;
    int lightBucketCoordinate(float position) const;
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
    mutable std::vector<std::uint64_t> sight_cache_;
    std::vector<float> visible_;
    std::vector<Pointf> sight_allies_;
    float sight_radius_{};
    std::vector<PreparedLight> lights_;
    int light_bucket_width_{};
    std::vector<std::vector<std::size_t>> light_buckets_;
};

#endif // KYS_SRC_BATTLE_FOG_OF_WAR_H
