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
    const auto horizontal = forward_ * (halfWidth_ / focal_);
    const auto vertical = forward_ * (halfHeight_ / focal_);
    sides_ = {horizontal + right_, horizontal - right_, vertical + up_, vertical - up_};
}

float Camera::horizonY() const
{
    // The vanishing line of the ground plane can lie outside the viewport.
    return halfHeight_ + focal_ * forward_.z / std::hypot(forward_.x, forward_.y);
}

float Camera::getDepth(const Pointf& p) const
{
    return dot(p - position_, forward_);
}

Pointf Camera::screenDirectionAtViewCenter(Pointf direction) const
{
    return { dot(direction, right_), -dot(direction, up_) };
}

Pointf Camera::project(Pointf point) const
{
    const auto relative = point - position_;
    const float z = std::max(dot(relative, forward_), near_plane_);
    const float scale = focal_ / z;
    return {halfWidth_ + dot(relative, right_) * scale,
        halfHeight_ - dot(relative, up_) * scale, z};
}

std::vector<Pointf> Camera::getProj(const std::vector<Pointf>& points) const
{
    std::vector<Pointf> out;
    out.reserve(points.size());
    for (const auto& point : points) out.push_back(project(point));
    return out;
}

bool Camera::groundRectMayBeVisible(Pointf minimum, Pointf maximum) const
{
    const auto center = (minimum + maximum) * .5f - position_;
    const float halfX = (maximum.x - minimum.x) * .5f;
    const float halfY = (maximum.y - minimum.y) * .5f;
    // Discard only when the entire region lies outside a single clipping plane; regions straddling the near plane or viewport edge are still processed.
    const auto outside = [&](Pointf normal, float boundary) {
        constexpr float tolerance = .01f;
        const float farthest = dot(center, normal) + halfX * std::abs(normal.x) + halfY * std::abs(normal.y);
        return farthest < boundary - tolerance;
    };
    return !outside(forward_, near_plane_) && std::ranges::none_of(sides_, [&](Pointf side) { return outside(side, 0); });
}

bool Camera::sameProjection(const Camera& other) const
{
    const auto samePoint = [](Pointf a, Pointf b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    return samePoint(position_, other.position_) && samePoint(forward_, other.forward_)
        && halfWidth_ == other.halfWidth_ && halfHeight_ == other.halfHeight_ && focal_ == other.focal_
        && near_plane_ == other.near_plane_;
}
