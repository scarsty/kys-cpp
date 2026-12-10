#ifndef KYS_SRC_UI_FOCUS_H
#define KYS_SRC_UI_FOCUS_H

#include "UiNavigation.h"
#include <algorithm>
#include <cmath>
#include <limits>

template <class Enabled> int nextUiFocus(int current, int count, int step, Enabled enabled)
{
    if (!count)
        return -1;
    if (current < 0 || current >= count)
        current = step < 0 ? 0 : -1;
    for (int visited = 0; visited < count; ++visited)
    {
        current = (current + count + step) % count;
        if (enabled(current))
            return current;
    }
    return -1;
}

inline int nextUiFocus(int current, int count, int step = 1)
{
    return nextUiFocus(current, count, step, [](int) { return true; });
}

template <class Frame, class Enabled>
int spatialUiFocus(int current, int count, UiNavigation direction, Frame frame, Enabled enabled)
{
    if (current < 0)
        return nextUiFocus(-1, count, 1, enabled);
    const auto origin = frame(current);
    const float sx = origin.x + origin.w / 2.0f;
    const float sy = origin.y + origin.h / 2.0f;
    float best = std::numeric_limits<float>::max();
    int chosen = current;
    for (int i = 0; i < count; ++i)
    {
        if (i == current || !enabled(i))
            continue;
        const auto target = frame(i);
        const float x = target.x + target.w / 2.0f - sx;
        const float y = target.y + target.h / 2.0f - sy;
        const float forward = direction.dx() * x + direction.dy() * y;
        if (forward <= 0)
            continue;
        const float across = std::abs(direction.dx() * y - direction.dy() * x);
        const float score = forward + across * 3;
        if (score < best)
        {
            best = score;
            chosen = i;
        }
    }
    return chosen;
}

#endif // KYS_SRC_UI_FOCUS_H
