#pragma once
#include "kys_map_geometry.h"
#include <array>

namespace kysppc
{
enum class GroundMode
{
    Disabled,
    Open,
    Ceiling,
    Cellar
};

// Work exclusively on the visual layer. Each flood enqueues a cell at most once.
inline GroundMode expandGroundTiles(const scene::Grid* tiles, scene::Grid& out, bool blackBase)
{
    const auto& floor = tiles[scene::Ground];
    const auto& wall = tiles[scene::Building];
    std::array<int, scene::cells> queue;
    int count = 0, covered = 0, empty = 0;
    std::array<int, 4 * scene::last> rim;
    int rimCount = 0;
    bool touchesEdge = false;
    auto border = [](int x, int y)
    {
        return x == 0 || x == scene::last || y == 0 || y == scene::last;
    };
    for (int x = 0; x < scene::side; ++x)
        for (int y = 0; y < scene::side; ++y)
        {
            out[x][y] = floor[x][y];
            if (floor[x][y] > 0)
            {
                touchesEdge |= border(x, y);
                if (wall[x][y] > 1) continue;
                // Prefer an equally near inland seed over a shoreline
                // running along the map edge (also repeated by the apron).
                if (border(x, y))
                    rim[rimCount++] = scene::index(x, y);
                else
                    queue[count++] = scene::index(x, y);
            }
            else
            {
                ++empty;
                if (wall[x][y] > 1) ++covered;
            }
        }
    if (!empty) return GroundMode::Open;
    for (int i = 0; i < rimCount; ++i) queue[count++] = rim[i];
    GroundMode mode = GroundMode::Open;
    if (blackBase && covered > scene::cells / 2)
        mode = GroundMode::Ceiling;
    else if (blackBase && empty > scene::cells / 2 && !touchesEdge && count)
        mode = GroundMode::Cellar;

    bool exterior[scene::side][scene::side]{ };
    if (mode != GroundMode::Open)
    {
        // Walk the void from outside. Cellar walls enclose even floorless
        // corridors. In caves, ceiling cells belong to the exterior void.
        std::array<int, scene::cells> outside;
        int end = 0;
        auto mark = [&](int x, int y)
        {
            if (floor[x][y] > 0 || exterior[x][y] || (mode == GroundMode::Cellar && wall[x][y] > 1)) return;
            exterior[x][y] = true;
            outside[end++] = scene::index(x, y);
        };
        for (int i = 0; i < scene::side; ++i)
        {
            mark(i, 0);
            mark(i, scene::last);
            mark(0, i);
            mark(scene::last, i);
        }
        for (int n = 0; n < end; ++n) scene::neighbors(outside[n] / scene::side, outside[n] % scene::side, mark);
    }

    if (mode == GroundMode::Cellar)
    {
        // A cellar has walls on either side of almost every outer floor
        // edge. Ignore enclosed holes when measuring exposed perimeter.
        int edges = 0, exposed = 0;
        for (int x = 1; x < scene::last; ++x)
            for (int y = 1; y < scene::last; ++y)
                if (floor[x][y] > 0)
                    scene::neighbors(x, y,
                        [&](int i, int j)
                        {
                            if (floor[i][j] > 0 || (!exterior[i][j] && wall[i][j] <= 1)) return;
                            ++edges;
                            if (wall[x][y] <= 1 && wall[i][j] <= 1) ++exposed;
                        });
        if (!edges || exposed * 10 > edges) mode = GroundMode::Open;
    }

    // First propagate only between unobstructed neighbors. Then restart
    // simultaneously from all painted cells to cover footings and pockets.
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass)
        {
            if (!empty) break;
            count = 0;
            for (int x = 0; x < scene::side; ++x)
                for (int y = 0; y < scene::side; ++y)
                    if (out[x][y] > 0) queue[count++] = scene::index(x, y);
        }
        for (int n = 0; n < count; ++n)
        {
            const int x = queue[n] / scene::side, y = queue[n] % scene::side;
            scene::neighbors(x, y,
                [&](int i, int j)
                {
                    if (out[i][j] > 0 || (mode != GroundMode::Open && exterior[i][j])) return;
                    if (wall[i][j] > 1 && (!pass || mode != GroundMode::Open)) return;
                    out[i][j] = out[x][y];
                    --empty;
                    queue[count++] = scene::index(i, j);
                });
        }
    }
    return mode;
}
}
