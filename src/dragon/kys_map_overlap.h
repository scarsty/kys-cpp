#pragma once
#include "kys_map_geometry.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <span>

namespace kysppc
{
// A traveller retracing a short stretch can stay on one page. The
// isometric projection requires one stride of padding per step on either
// axis. Keep a working centre across small variations in the turning points.
class PageTurns
{
    TPosition last{ -1, -1 }, turn{ -1, -1 }, direction{ };
    std::optional<TPosition> center;
    bool firstLeg = true;

    static int distance(TPosition a, TPosition b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); }

public:
    std::optional<TPosition> step(int x, int y, int radius)
    {
        if (x == last.x && y == last.y) return center;
        const int dx = x - last.x, dy = y - last.y;
        // A late frame can include steps around a corner. The projected
        // distances are |dx+dy| and |dx-dy|. Their maximum is |dx|+|dy|.
        if (last.x < 0 || distance(last, { x, y }) > radius)
            *this = { };
        else
        {
            // The first straight leg starts at the entry point. It can
            // establish a useful centre as soon as the first turn occurs.
            if (!direction.x && !direction.y) turn = last;
            if (direction.x * dx + direction.y * dy < 0)
            {
                if (!center && distance(last, turn) <= 2 * radius)
                {
                    // A map entrance stays fixed. Leave the spare step
                    // at the other end. Later, round toward the returning
                    // destination and split rounding on two odd axes.
                    const auto a = firstLeg ? last : turn, b = firstLeg ? turn : last;
                    const int mx = std::midpoint(a.x, b.x);
                    const int my = (a.x - b.x) % 2 ? std::midpoint(b.y, a.y) : std::midpoint(a.y, b.y);
                    center = TPosition{ mx, my };
                }
                firstLeg = false;
                turn = last;
            }
            if (center && distance(*center, { x, y }) > radius) center.reset();
            direction = { dx, dy };
        }
        last = { x, y };
        return center;
    }

    // When approaching an edge of a short-route page while the opposite
    // observed turnaround still has slack within the radius, shift the
    // working centre toward the travel direction so both ends stay covered.
    std::optional<TPosition> extend(int x, int y, int dx, int dy, int radius) const
    {
        if (!center || turn.x < 0 || (!dx && !dy)) return std::nullopt;
        const int sx = std::abs(dx) >= std::abs(dy) ? (dx > 0 ? 1 : -1) : 0;
        const int sy = sx ? 0 : (dy > 0 ? 1 : -1);
        if ((x - center->x) * sx + (y - center->y) * sy < 0) return std::nullopt;
        const int slack = radius - distance(*center, turn);
        if (slack <= 0) return std::nullopt;
        TPosition shifted = *center;
        for (int i = 0; i < slack; ++i)
        {
            const TPosition next{ shifted.x + sx, shifted.y + sy };
            if (distance(next, turn) > radius) break;
            shifted = next;
        }
        if (shifted.x == center->x && shifted.y == center->y) return std::nullopt;
        return shifted;
    }
};

// Two remote events must not force a redraw of the room between them.
// Union intersecting clips until they are disjoint, including intersections
// introduced by the union itself. Replaying translucent art twice darkens it.
class MapDamage
{
    std::array<SDL_Rect, 8> areas{ };
    size_t used = 0;

public:
    explicit MapDamage(SDL_Rect r = { }) { add(r); }

    std::span<const SDL_Rect> clips() const { return { areas.data(), used }; }

    // An interrupted slide already moved the overlap into the new page
    // coordinates. Only the unfinished ends of its clips need replaying.
    void inherit(const MapDamage& pending, int painted, SDL_Rect overlap, int dx, int dy)
    {
        for (auto r : pending.clips())
        {
            const int done = std::max(0, painted - r.y);
            if (done >= r.h) continue;
            r.x -= dx;
            r.y += done - dy;
            r.h -= done;
            SDL_Rect visible;
            if (SDL_GetRectIntersection(&r, &overlap, &visible)) add(visible);
        }
    }

    void add(SDL_Rect r)
    {
        if (r.w <= 0 || r.h <= 0) return;
        for (size_t i = 0; i < used;)
        {
            if (used < areas.size() && !SDL_HasRectIntersection(&areas[i], &r))
            {
                ++i;
                continue;
            }
            // Limit the number of clips checked for each tile even on a
            // heavily animated map. Extra changes can expand an older one.
            SDL_Rect joined;
            SDL_GetRectUnion(&areas[i], &r, &joined);
            r = joined;
            areas[i] = areas[--used];
            i = 0;
        }
        areas[used++] = r;
    }
};

// Match the two ordered sequences by traversal key. Equal-depth trees
// can swap and scene events can shift later indices. Compare the actual
// samples too, and invalidate both footprints if they disagree.
template <class List, class Equal, class Damage, class Visit>
void mapChanges(const List& before, const List& after, SDL_Rect overlap, Equal equal, Damage damage, Visit visit)
{
    const auto include = [&](SDL_Rect bounds)
    {
        SDL_Rect intersection;
        if (SDL_GetRectIntersection(&overlap, &bounds, &intersection)) visit(intersection);
    };
    auto a = before.begin(), b = after.begin();
    while (a != before.end() || b != after.end())
    {
        if (b == after.end() || (a != before.end() && a->order < b->order))
            include(damage(*a++, true, nullptr));
        else if (a == before.end() || b->order < a->order)
            include(damage(*b++, false, nullptr));
        else
        {
            if (!equal(*a, *b))
            {
                include(damage(*a, true, &*b));
                include(damage(*b, false, &*a));
            }
            ++a;
            ++b;
        }
    }
}
}    // namespace kysppc
