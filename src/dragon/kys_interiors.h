#pragma once

#include "kys_biome.h"

namespace kysppc::biome
{
struct Opening
{
    int i, j, radius;
    Finish floor;
};

enum class WindowSource : uint8_t
{
    Blocked,
    Daylight,
    Room
};

struct WindowLight
{
    WindowSource source{ };
    uint8_t power{ };    // Daylight through the opening or warm fill from the room behind it.
    int reach{ };        // Logical pixels in front of the window.
    bool operator==(const WindowLight&) const = default;
};

// Resolve connections on the original map once. A camera move, an event
// frame or an expanded ground apron must never create a new light source.
struct Interiors
{
    struct Cell
    {
        Finish floor{ };
        bool blocked{ }, occupied{ }, naturalWater{ };
        uint8_t roomLight{ };
        const Binding* scenery{ };    // First layer above the floor, including walls, furniture and lamps.

        bool room() const { return !blocked && (floor == Finish::Stone || floor == Finish::Wood || cloth(floor)); }
    };

    std::array<Cell, scene::cells> cells{ };
    std::vector<Opening> openings;
    bool cavern{ }, underground{ }, rockVoid{ };

    WindowLight window(int i, int j, const Binding* panel) const;
    void connect(RoomLighting settings = { });

private:
    RoomLighting lighting;
    void connectRooms();
    void connectCaves();
};
}    // namespace kysppc::biome
