#pragma once

#include <array>

#include "core/Math.h"
#include "scene/Camera.h"

namespace astra {

enum class GizmoMode { Translate, Rotate };
enum class GizmoAxis { None = -1, X = 0, Y = 1, Z = 2 };

struct GizmoScreenSegment {
    Vec2 Start{};
    Vec2 End{};
    bool Visible = false;
};

struct GizmoDragState {
    bool Active = false;
    GizmoMode Mode = GizmoMode::Translate;
    GizmoAxis Axis = GizmoAxis::None;
    Vec3 Center{};
    Vec3 PlaneNormal{};
    Vec3 StartPosition{};
    Quat StartRotation = Quat::Identity();
    Vec3 StartVector{};
    float StartProjection = 0.0f;
    float LastAngle = 0.0f;
    float TotalAngle = 0.0f;
};

Vec3 GizmoAxisVector(GizmoAxis axis);
bool ProjectWorldToScreen(const Camera& camera, const Vec3& world,
    const Vec2& origin, const Vec2& size, Vec2& result);
bool ScreenPointToRay(const Camera& camera, const Vec2& point,
    const Vec2& origin, const Vec2& size, Vec3& rayOrigin, Vec3& rayDirection);
bool IntersectRayPlane(const Vec3& rayOrigin, const Vec3& rayDirection,
    const Vec3& planePoint, const Vec3& planeNormal, Vec3& hit);

bool BeginGizmoDrag(GizmoDragState& drag, GizmoMode mode, GizmoAxis axis,
    const Vec3& center, const Vec3& objectPosition, const Quat& objectRotation,
    const Vec3& rayOrigin, const Vec3& rayDirection, const Vec3& cameraPosition);
bool UpdateGizmoDrag(GizmoDragState& drag, const Vec3& rayOrigin,
    const Vec3& rayDirection, Vec3& objectPosition, Quat& objectRotation);

float DistanceSquaredToSegment(const Vec2& point, const Vec2& start, const Vec2& end);
int HitTestGizmoSegments(const Vec2& point,
    const std::array<GizmoScreenSegment, 3>& segments, float thresholdPixels);

} // namespace astra
