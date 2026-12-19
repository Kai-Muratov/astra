#pragma once

#include <cmath>
#include <string>

#include "physics/PhysicsWorld.h"

namespace astra {

struct ScenePhysicsData {
    // Disabled is the default so legacy scenes and newly created render-only
    // objects keep their existing behavior until physics is explicitly enabled.
    bool Enabled = false;
    PhysicsShape Shape = PhysicsShape::Box;
    PhysicsMotion Motion = PhysicsMotion::Static;
    // Local collision dimensions. Scene scale is applied when a Play world is
    // built; box scale is component-wise and sphere scale must be uniform.
    Vec3 HalfExtents{0.5f, 0.5f, 0.5f};
    float Radius = 0.5f;
    float Mass = 1.0f;
    float Friction = 0.5f;
    float Restitution = 0.0f;
    float LinearDamping = 0.05f;
    float AngularDamping = 0.05f;
    bool AllowSleeping = true;
};

inline bool ValidateScenePhysics(const ScenePhysicsData& value, std::string& error) {
    error.clear();
    if (value.Shape != PhysicsShape::Box && value.Shape != PhysicsShape::Sphere) {
        error = "Unknown physics shape";
        return false;
    }
    if (value.Motion != PhysicsMotion::Static && value.Motion != PhysicsMotion::Dynamic) {
        error = "Unknown physics motion type";
        return false;
    }
    const float scalars[] = {value.Radius, value.Mass, value.Friction, value.Restitution,
        value.LinearDamping, value.AngularDamping, value.HalfExtents.x,
        value.HalfExtents.y, value.HalfExtents.z};
    for (const float scalar : scalars) {
        if (!std::isfinite(scalar)) {
            error = "Physics dimensions and material values must be finite";
            return false;
        }
    }
    if (value.HalfExtents.x <= 0.0f || value.HalfExtents.y <= 0.0f ||
        value.HalfExtents.z <= 0.0f || value.Radius <= 0.0f || value.Mass <= 0.0f ||
        value.Friction < 0.0f || value.Restitution < 0.0f || value.LinearDamping < 0.0f ||
        value.AngularDamping < 0.0f) {
        error = "Physics dimensions and mass must be positive; material values cannot be negative";
        return false;
    }
    return true;
}

} // namespace astra
