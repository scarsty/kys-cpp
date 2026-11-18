#pragma once
#include "Point.h"
#include <vector>

class Camera
{
public:
    Camera(Pointf position, Pointf center, float width, float height, float fov, float nearPlane);

    float getDepth(const Pointf& p) const;

    float getNearPlane() const { return near_plane_; }

    Pointf project(Pointf point) const;
    std::vector<Pointf> getProj(const std::vector<Pointf>& points) const;

private:
    Pointf position_, forward_, right_, up_;
    float halfWidth_{}, halfHeight_{}, focal_{}, near_plane_{};
};
