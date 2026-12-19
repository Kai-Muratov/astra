#pragma once

#include "core/Math.h"

namespace astra {

class Camera {
public:
    Vec3 Position{4.0f, 3.0f, -6.0f};
    Vec3 Target{0.0f, 1.0f, 0.0f};
    Vec3 Up{0.0f, 1.0f, 0.0f};
    float FieldOfViewDegrees = 55.0f;
    float NearPlane = 0.1f;
    float FarPlane = 120.0f;
    float AspectRatio = 16.0f / 9.0f;

    Mat4 View() const { return LookAtRH(Position, Target, Up); }
    Mat4 Projection() const {
        return PerspectiveRH(Radians(FieldOfViewDegrees), AspectRatio, NearPlane, FarPlane);
    }
    // Mat4 and HLSL use column vectors: world -> view -> clip.
    Mat4 ViewProjection() const { return Projection() * View(); }
    Vec3 Forward() const { return Normalize(Target - Position); }
};

} // namespace astra
