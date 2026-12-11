#ifndef KYS_SRC_CAMERA_H
#define KYS_SRC_CAMERA_H

#include "Point.h"
#include <array>
#include <vector>

class Camera
{
public:
    Camera(Pointf position, Pointf center, float width, float height, float fov, float nearPlane);

    float horizonY() const;
    float getDepth(const Pointf& p) const;

    float getNearPlane() const { return near_plane_; }
    float viewportWidth() const { return halfWidth_ * 2.0f; }
    float viewportHeight() const { return halfHeight_ * 2.0f; }

    Pointf project(Pointf point) const;
    Pointf screenDirectionAtViewCenter(Pointf direction) const;
    std::vector<Pointf> getProj(const std::vector<Pointf>& points) const;
    bool groundRectMayBeVisible(Pointf minimum, Pointf maximum) const;
    bool sameProjection(const Camera& other) const;

private:
    Pointf position_, forward_, right_, up_;
    std::array<Pointf, 4> sides_;
    float halfWidth_{}, halfHeight_{}, focal_{}, near_plane_{};
};

#endif // KYS_SRC_CAMERA_H
