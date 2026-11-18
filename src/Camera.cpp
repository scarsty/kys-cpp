#include "Camera.h"
#include <algorithm>

#include <cmath>
#include <numbers>

namespace
{
float dot(const Pointf& a, const Pointf& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Pointf cross(const Pointf& a, const Pointf& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

Pointf normalized(Pointf p)
{
    const auto n = p.norm();
    if (n > 0)
    {
        p *= 1.0 / n;
    }
    return p;
}
}

Camera::Camera(Pointf position, Pointf center, float width, float height, float fov, float nearPlane)
    : position_(position), forward_(normalized(center - position)),
      halfWidth_(width * 0.5f), halfHeight_(height * 0.5f), near_plane_(nearPlane)
{
    if (forward_.norm() == 0) forward_ = {0, 1, 0};
    right_ = normalized(cross(forward_, {0, 0, 1}));
    if (right_.norm() == 0) right_ = normalized(cross(forward_, {0, 1, 0}));
    up_ = cross(right_, forward_);
    const float fovRadians = fov * std::numbers::pi_v<float> / 180.0f;
    focal_ = halfHeight_ / std::tan(fovRadians * 0.5f);
}

float Camera::getDepth(const Pointf& p) const
{
    return dot(p - position_, forward_);
}

Pointf Camera::project(Pointf point) const
{
    const auto relative = point - position_;
    const float z = std::max(dot(relative, forward_), near_plane_);
    return {halfWidth_ + dot(relative, right_) * focal_ / z,
        halfHeight_ - dot(relative, up_) * focal_ / z, z};
}

std::vector<Pointf> Camera::getProj(const std::vector<Pointf>& points) const
{
    std::vector<Pointf> out;
    out.reserve(points.size());
    for (const auto& point : points) out.push_back(project(point));
    return out;
}
