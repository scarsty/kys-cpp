#pragma once
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace kysppc
{
struct TPosition
{
    int x = 0, y = 0;
};

struct TBuildInfo
{
    int c = 0;
    int b = 0, x = 0, y = 0;
};

// Packed facing numbers, also used by StepAction. Battle BFS has its own
// traversal order and must not use this table for tie-breaking.
namespace facing
{
enum Direction
{
    NegativeX = 0,
    PositiveY = 1,
    NegativeY = 2,
    PositiveX = 3
};

constexpr TPosition offsets[]{ { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 0 } };
constexpr int count = int(std::size(offsets));

constexpr bool valid(int value) { return unsigned(value) < count; }

constexpr int opposite(int value) { return count - 1 - value; }

// For diagonal attacks, prefer the X axis on ties. Movement supplies one nonzero axis.
inline int toward(int dx, int dy)
{
    if (std::abs(dx) >= std::abs(dy)) return dx < 0 ? NegativeX : PositiveX;
    return dy < 0 ? NegativeY : PositiveY;
}

constexpr int fromScreen(float dx, float dy)
{ return dx >= 0 ? (dy < 0 ? NegativeX : PositiveY) : (dy < 0 ? NegativeY : PositiveX); }
}

namespace walk
{
constexpr int firstPicture = 2501, framesPerFacing = 7;
constexpr int firstStepTicks = 4;

// Frame zero is the standing pose. Walking cycles through frames one to six.
constexpr int nextFrame(int frame) { return frame + 1 < framesPerFacing ? frame + 1 : 1; }

constexpr int picture(int direction, int frame = 0, int first = firstPicture)
{ return first + direction * framesPerFacing + frame; }

constexpr int idlePicture(int direction, int frame)
{
    constexpr int first = firstPicture + facing::count * framesPerFacing;
    return first + direction * (framesPerFacing - 1) + frame - 1;
}

constexpr int shipPicture(int direction, int frame)
{
    constexpr int first = 3715, poses = 4;
    return first + direction * poses + (frame + 1) / 2;
}
}

// DOS world, scene and battle maps store doubled sprite IDs. Animation
// instructions can advance by one packed unit, displaying a sprite twice.
namespace mapPicture
{
constexpr int unitsPerSprite = 2;

constexpr int encode(int sprite) { return sprite * unitsPerSprite; }

constexpr int decode(int word) { return word / unitsPerSprite; }
}

enum class MapKind
{
    World,
    Scene,
    Battle
};

// A draw's role can differ from the stored plane. The upper plane holds
// both freestanding objects and art that inherits the supporting wall.
enum class DrawLayer
{
    Unspecified,
    Ground,
    RaisedGround,
    Building,
    Upper,
    Mounted,
    Event
};

namespace iso
{
// Logical pixels, before camera translation and output scaling.
constexpr int tileWidth = 36, tileHeight = 18;
constexpr int stepX = tileWidth / 2, stepY = tileHeight / 2;
constexpr int groundAnchorX = 17, groundAnchorY = 16;
constexpr int groundCenterX = stepX - groundAnchorX, groundCenterY = stepY - groundAnchorY;

constexpr int x(int i, int j) { return (j - i) * stepX; }

constexpr int y(int i, int j) { return (i + j) * stepY; }

constexpr std::pair<int, int> cell(int x, int y)
{
    static_assert(stepX == 2 * stepY);
    return { (2 * y - x) / tileWidth, (2 * y + x) / tileWidth };
}
}

namespace world
{
constexpr int side = 480, last = side - 1, cells = side * side;
using Grid = int16_t[side][side];

constexpr bool valid(int x, int y) { return unsigned(x) < side && unsigned(y) < side; }

constexpr bool interior(int x, int y) { return x > 0 && x < last && y > 0 && y < last; }

// Entrance records reserve zero for absent coordinates but can name the last row.
constexpr bool validEntrance(int x, int y) { return x > 0 && y > 0 && valid(x, y); }

constexpr int index(int x, int y) { return x * side + y; }
}

namespace scene
{
constexpr int side = 64, last = side - 1, cells = side * side;
using Grid = int16_t[side][side];

// The original event table stores the last frame before the first, and Y before X.
enum EventField
{
    EventBlocking = 0,
    EventUnknown = 1,    // Preserved in DOS edits but not interpreted by the engine.
    EventTalkScript = 2,
    EventItemScript = 3,
    EventStepScript = 4,
    EventPicture = 5,
    EventLastFrame = 6,
    EventFirstFrame = 7,
    EventFrameOffset = 8,
    EventY = 9,
    EventX = 10,
    EventFieldCount
};

constexpr int eventSlots = 200;
using EventRecord = std::array<int16_t, EventFieldCount>;
using EventTable = EventRecord[eventSlots];
static_assert(sizeof(EventTable) == 4400);    // One scene in alldef.grp

// The original scene renderer substitutes a raised black tile for this marker.
constexpr int ceilingMarker = 1941, ceilingLift = 50;

enum Plane
{
    Ground = 0,
    Building = 1,
    Upper = 2,
    Event = 3,
    Elevation = 4,
    UpperElevation = 5,
    PlaneCount
};

using Tiles = Grid[PlaneCount];
static_assert(sizeof(Tiles) == 49152);    // One scene in allsin.grp

constexpr bool valid(int i, int j) { return unsigned(i) < side && unsigned(j) < side; }

constexpr int index(int i, int j) { return i * side + j; }

// This order breaks ties in the ground expansion flood.
inline void neighbors(int i, int j, auto visit)
{
    if (i) visit(i - 1, j);
    if (i < last) visit(i + 1, j);
    if (j) visit(i, j - 1);
    if (j < last) visit(i, j + 1);
}

inline void neighbors(int cell, auto visit)
{
    neighbors(cell / side, cell % side,
        [&](int i, int j)
        {
            visit(index(i, j));
        });
}
}

namespace battle
{
// Only the ground and building planes come from the map. The rest belong
// to the live battle and must keep their original indices for scripts.
constexpr int terrainPlanes = 2;
using Terrain = scene::Grid[terrainPlanes];

// Movement search and playback must break ties in the original order.
constexpr std::pair<int, int> stepOffsets[]{ { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

enum Plane
{
    Actors = terrainPlanes,
    Selection = 3,
    Effect = 4,
    InitialRange = 6,
    Adjacent = 7,
    PlaneCount
};
}
}    // namespace kysppc
