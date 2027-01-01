#include "kys_interiors.h"

#include <cmath>
#include <functional>

namespace kysppc::biome
{
// Compute a diffuse fill once for each connected indoor floor. The old
// maps rarely place actual lamp sprites indoors. Take the strongest fill
// suggested by the room's floor finishes and any registered fixtures.
// A floor continuing under a partition must never connect the two sides.
void Interiors::connectRooms()
{
    std::array<bool, scene::cells> seen{ };
    std::vector<int> room;
    for (int n = 0; n < scene::cells; ++n)
    {
        if (seen[n]) continue;
        if (!cells[n].room())
        {
            cells[n].roomLight = 0;
            continue;
        }
        room.assign(1, n);
        seen[n] = true;
        int light = 0;
        for (size_t p = 0; p < room.size(); ++p)
        {
            const int at = room[p];
            const auto& c = cells[at];
            const int fill = cloth(c.floor) ? lighting.carpet :
                c.floor == Finish::Wood     ? lighting.wood :
                                              lighting.stone;
            light = std::max(light, fill);
            if (c.scenery && c.scenery->radius && !c.scenery->lantern)
            {
                const int fixtureFill = c.scenery->power * 7 / 8;
                light = std::max(light, fixtureFill);
            }
            scene::neighbors(at,
                [&](int adj)
                {
                    if (seen[adj] || !cells[adj].room()) return;
                    seen[adj] = true;
                    room.push_back(adj);
                });
        }
        for (int cell : room) { cells[cell].roomLight = uint8_t(light); }
    }
}

// In the 2:1 projection +i or +j is the visible side of the wall. Incoming
// daylight and light escaping towards the viewer travel in opposite directions.
WindowLight Interiors::window(int i, int j, const Binding* panel) const
{
    if (!scene::valid(i, j) || !panel || !panel->surface.opening || cells[scene::index(i, j)].scenery != panel)
    {
        return { };
    }
    const int di = panel->slope > 0, dj = 1 - di;
    if (!scene::valid(i - di, j - dj) || !scene::valid(i + di, j + dj)) { return { }; }
    const auto& back = cells[scene::index(i - di, j - dj)];
    const auto& front = cells[scene::index(i + di, j + dj)];
    if (back.blocked || front.blocked || back.floor == Finish::Void || front.floor == Finish::Void) { return { }; }
    if (back.room())
    {
        // A carved vent already shows the actual scene through its alpha.
        // Paper diffuses the light behind it. Interior partitions are dimmer.
        if (panel->finish != Finish::Paper || !back.roomLight) { return { }; }
        // A short veranda often shares the floor ID of the hall. Trace
        // towards the courtyard through at most two bays of decking.
        constexpr int verandaDepth = 2;
        int reach = iso::stepX * verandaDepth;
        bool outside = false;
        for (int d = 1; d <= verandaDepth + 1; ++d)
        {
            if (!scene::valid(i + d * di, j + d * dj))
            {
                reach = iso::stepX * (d - 1);
                break;
            }
            const auto& c = cells[scene::index(i + d * di, j + d * dj)];
            if (c.blocked && c.scenery && c.scenery->surface.family == "column") { continue; }
            if (c.blocked || c.floor == Finish::Void)
            {
                reach = iso::stepX * (d - 1);
                break;
            }
            if (!c.room()) { outside = true; }
        }
        const int power = outside ? back.roomLight : back.roomLight * lighting.partition / 255;
        if (!power) return { };
        return { WindowSource::Room, uint8_t(power), reach };
    }
    constexpr int daylightDepth = 6;
    int count = 0;
    for (; count < daylightDepth; ++count)
    {
        i += di;
        j += dj;
        if (!scene::valid(i, j) || !cells[scene::index(i, j)].room()) { break; }
    }
    if (!count) return { };
    return { WindowSource::Daylight, panel->surface.opening, count * iso::stepX };
}

void Interiors::connect(RoomLighting settings)
{
    lighting = settings;
    // Preserve the original carpet's fill when details are toggled off.
    // The cave pass may then designate an enclosed patch as hot rock.
    connectRooms();
    connectCaves();
}

void Interiors::connectCaves()
{
    openings.clear();
    const auto floors = std::ranges::count_if(cells,
        [](const Cell& c)
        {
            return caveFloor(c.floor);
        });
    const auto empty = std::ranges::count(cells, Finish::Void, &Cell::floor);
    cavern = floors != 0;
    underground = cavern && floors * 4 >= (scene::cells - empty) * 3;
    if (!cavern) { return; }
    // A carpet can double as a pit in a slate cavern. Test the whole
    // component, including adjacent unregistered and raised ground.
    std::array<bool, scene::cells> seen{ };
    std::vector<int> patch;
    for (int n = 0; n < scene::cells; ++n)
    {
        if (seen[n] || cells[n].floor != Finish::Hearth) { continue; }
        patch.assign(1, n);
        seen[n] = true;
        bool slate = false, mixed = false;
        for (size_t at = 0; at < patch.size(); ++at)
        {
            const int p = patch[at];
            scene::neighbors(p,
                [&](int adj)
                {
                    const auto floor = cells[adj].floor;
                    if (floor == Finish::Hearth)
                    {
                        if (!seen[adj])
                        {
                            patch.push_back(adj);
                            seen[adj] = true;
                        }
                    }
                    else if (floor == Finish::Slate) { slate = true; }
                    else if (floor != Finish::Void) { mixed = true; }
                });
        }
        if (slate && !mixed)
        {
            for (int i : patch) { cells[i].floor = Finish::HotRock; }
        }
    }
    // Let fire light the whole volcanic chamber. The same slate also
    // occurs in wet caves, so only a verified hot bed suppresses the sky.
    if (std::ranges::any_of(cells,
            [](const Cell& c)
            {
                return c.floor == Finish::HotRock;
            }))
    {
        return;
    }
    // Sealed vaults use the same ground as a natural cave. Leave them
    // to sconces and braziers unless there are actual exposed crags.
    if (std::ranges::none_of(cells,
            [](const Cell& c)
            {
                return c.scenery && caveFace(c.scenery->finish);
            }))
    {
        return;
    }
    // A wide floor alone is not evidence of a roof opening. Prefer a
    // clear approach to a natural rear face, independent of camera and
    // time of day. Keep the middle of a broad grotto eligible too.
    std::array<int, scene::cells> space{ };
    for (int n = 0; n < scene::cells; ++n)
    {
        const auto& c = cells[n];
        if (caveFloor(c.floor) && !c.occupied)
        {
            space[n] = 1 + std::min(n % scene::side ? space[n - 1] : 0, n >= scene::side ? space[n - scene::side] : 0);
        }
    }

    struct Candidate
    {
        int n;
        uint32_t score;
    };

    std::vector<Candidate> candidates;
    for (int n = scene::cells - 1; n >= 0; --n)
    {
        if (!space[n]) { continue; }
        space[n] = std::min(space[n],
            1
                + std::min(n % scene::side < scene::last ? space[n + 1] : 0,
                    n + scene::side < scene::cells ? space[n + scene::side] : 0));
        if (space[n] < 3) { continue; }
        bool crag = false;
        for (int d = 1; d <= space[n] + 3 && d <= n / scene::side; ++d)
        {
            const auto& c = cells[n - scene::side * d];
            if (!c.occupied && caveFloor(c.floor)) { continue; }
            crag = c.scenery && caveFace(c.scenery->finish);
            break;
        }
        if (!crag && space[n] < 6) { continue; }
        candidates.push_back({ n, (uint32_t(space[n]) << 24) | (visualHash(n + 311) >> 8) });
    }
    std::ranges::sort(candidates, std::greater{ }, &Candidate::score);
    for (const auto& c : candidates)
    {
        const int i = c.n / scene::side, j = c.n % scene::side;
        if (std::ranges::any_of(openings,
                [&](const Opening& o)
                {
                    const int gap = std::max(18, 12 + o.radius);
                    return (o.i - i) * (o.i - i) + (o.j - j) * (o.j - j) < gap * gap;
                }))
        {
            continue;
        }
        openings.push_back({ i, j, space[c.n], cells[c.n].floor });
        if (openings.size() == 3) { break; }
    }
}
}    // namespace kysppc::biome
