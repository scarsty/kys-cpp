#ifndef KYS_SRC_UI_TYPES_H
#define KYS_SRC_UI_TYPES_H

// Geometry types in fixed logical canvas coordinates; SDL/window coordinates are converted only at input and render boundaries.
struct UiPoint
{
    float x{ };
    float y{ };
    bool operator==(const UiPoint&) const = default;
};

struct UiSize
{
    int w{ };
    int h{ };
    bool operator==(const UiSize&) const = default;
};

template <typename T>
struct UiRectangle
{
    T x{ };
    T y{ };
    T w{ };
    T h{ };

    bool contains(UiPoint point) const
    {
        return point.x >= x && point.x < x + w && point.y >= y && point.y < y + h;
    }

    bool operator==(const UiRectangle&) const = default;
};

using UiRect = UiRectangle<int>;
using UiFloatRect = UiRectangle<float>;

#endif // KYS_SRC_UI_TYPES_H
