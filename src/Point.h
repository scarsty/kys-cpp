#ifndef KYS_SRC_POINT_H
#define KYS_SRC_POINT_H

#include <cmath>

enum Towards
{
    Towards_RightUp = 0,
    Towards_RightDown = 1,
    Towards_LeftUp = 2,
    Towards_LeftDown = 3,
    Towards_None
};

template <typename T>
struct Point_
{
public:
    Point_() { }

    Point_(T x1, T y1, T z1 = 0) : x(x1), y(y1), z(z1) { }

    T x{ 0 }, y{ 0 }, z{ 0 };

    T norm() const
    {
        return sqrt(x * x + y * y + z * z);
    }

    Point_<T>& normTo(T n)
    {
        T n1 = sqrt(x * x + y * y + z * z);
        if (n1 != 0)
        {
            x *= n / n1;
            y *= n / n1;
            z *= n / n1;
        }
        return *this;
    }

    Point_<T>& normXYTo(T n)
    {
        T n1 = sqrt(x * x + y * y);
        if (n1 != 0)
        {
            x *= n / n1;
            y *= n / n1;
        }
        return *this;
    }

    Point_<T>& operator*=(double f)
    {
        x = static_cast<T>(x * f);
        y = static_cast<T>(y * f);
        z = static_cast<T>(z * f);
        return *this;
    }

    Point_<T>& operator+=(const Point_<T>& p)
    {
        x += p.x;
        y += p.y;
        z += p.z;
        return *this;
    }

    Point_<T>& rotate(double angle)
    {
        double angle0 = getAngle();
        angle = angle0 + angle;
        auto n = sqrt(x * x + y * y);
        x = n * cos(angle);
        y = n * sin(angle);
        return *this;
    }

    double getAngle()
    {
        return atan2f(y, x);
    }
};

template <typename T>
inline Point_<T> operator+(const Point_<T> l, const Point_<T> r)
{
    return Point_<T>(l.x + r.x, l.y + r.y, l.z + r.z);
}

template <typename T>
inline Point_<T> operator-(const Point_<T> l, const Point_<T> r)
{
    return Point_<T>(l.x - r.x, l.y - r.y, l.z - r.z);
}

template <typename T>
inline Point_<T> operator-(const Point_<T> l)
{
    return Point_<T>(-l.x, -l.y, -l.z);
}

template <typename T>
inline Point_<T> operator*(double f, Point_<T> p)
{
    return p *= f;
}

template <typename T>
inline Point_<T> operator*(Point_<T> p, double f)
{
    return p *= f;
}

using Point = Point_<int>;
using Pointf = Point_<float>;

inline int realTowardsToFaceTowards(const Pointf& t)
{
    if (t.x >= 0 && t.y > 0) { return Towards_RightDown; }
    if (t.x > 0 && t.y <= 0) { return Towards_RightUp; }
    if (t.x < 0 && t.y >= 0) { return Towards_LeftDown; }
    if (t.x <= 0 && t.y < 0) { return Towards_LeftUp; }
    return Towards_None;
}

inline double EuclidDis(double x, double y)
{
    return sqrt(x * x + y * y);
}

inline double EuclidDis(Pointf& p1, Pointf p2)
{
    return EuclidDis(p1.x - p2.x, p1.y - p2.y);
}

inline void norm(double& x, double& y, double n0 = 1)
{
    auto n = sqrt(x * x + y * y);
    if (n > 0)
    {
        x *= n0 / n;
        y *= n0 / n;
    }
}

#endif // KYS_SRC_POINT_H
