#include "editor/GizmoMath.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace astra {
namespace {

Vec3 Perpendicular(const Vec3& axis) {
    const Vec3 helper = std::fabs(axis.y) < 0.9f
        ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    return Normalize(Cross(axis, helper));
}

float WrapAngle(float angle) {
    return std::remainder(angle, 2.0f * kPi);
}

} // namespace

Vec3 GizmoAxisVector(GizmoAxis axis) {
    switch (axis) {
    case GizmoAxis::X: return {1.0f, 0.0f, 0.0f};
    case GizmoAxis::Y: return {0.0f, 1.0f, 0.0f};
    case GizmoAxis::Z: return {0.0f, 0.0f, 1.0f};
    case GizmoAxis::None:
    default: return {};
    }
}

bool ProjectWorldToScreen(const Camera& camera, const Vec3& world,
    const Vec2& origin, const Vec2& size, Vec2& result) {
    const Vec4 clip = camera.ViewProjection().Transform({world, 1.0f});
    if (clip.w <= 0.0001f || clip.z < 0.0f) return false;
    const float inverseW = 1.0f / clip.w;
    const float x = clip.x * inverseW;
    const float y = clip.y * inverseW;
    result = {
        origin.x + (x * 0.5f + 0.5f) * size.x,
        origin.y + (0.5f - y * 0.5f) * size.y};
    return std::isfinite(result.x) && std::isfinite(result.y);
}

bool ScreenPointToRay(const Camera& camera, const Vec2& point,
    const Vec2& origin, const Vec2& size, Vec3& rayOrigin, Vec3& rayDirection) {
    if (size.x <= 0.0f || size.y <= 0.0f) return false;
    Mat4 inverseViewProjection;
    if (!TryInverse(camera.ViewProjection(), inverseViewProjection)) return false;
    const float x = ((point.x - origin.x) / size.x) * 2.0f - 1.0f;
    const float y = 1.0f - ((point.y - origin.y) / size.y) * 2.0f;
    const Vec4 nearClip = inverseViewProjection.Transform({x, y, 0.0f, 1.0f});
    const Vec4 farClip = inverseViewProjection.Transform({x, y, 1.0f, 1.0f});
    if (std::fabs(nearClip.w) <= kEpsilon || std::fabs(farClip.w) <= kEpsilon) return false;
    rayOrigin = {nearClip.x / nearClip.w, nearClip.y / nearClip.w, nearClip.z / nearClip.w};
    const Vec3 farPosition = {farClip.x / farClip.w, farClip.y / farClip.w, farClip.z / farClip.w};
    rayDirection = Normalize(farPosition - rayOrigin);
    return LengthSquared(rayDirection) > kEpsilon;
}

bool IntersectRayPlane(const Vec3& rayOrigin, const Vec3& rayDirection,
    const Vec3& planePoint, const Vec3& planeNormal, Vec3& hit) {
    const float normalLength = Length(planeNormal);
    if (normalLength <= kEpsilon) return false;
    const Vec3 normal = planeNormal / normalLength;
    const float denominator = Dot(rayDirection, normal);
    if (std::fabs(denominator) <= kEpsilon) return false;
    const float distance = Dot(planePoint - rayOrigin, normal) / denominator;
    if (distance < 0.0f || !std::isfinite(distance)) return false;
    hit = rayOrigin + rayDirection * distance;
    return std::isfinite(hit.x) && std::isfinite(hit.y) && std::isfinite(hit.z);
}

bool BeginGizmoDrag(GizmoDragState& drag, GizmoMode mode, GizmoAxis axis,
    const Vec3& center, const Vec3& objectPosition, const Quat& objectRotation,
    const Vec3& rayOrigin, const Vec3& rayDirection, const Vec3& cameraPosition) {
    if (axis == GizmoAxis::None) return false;
    const Vec3 direction = GizmoAxisVector(axis);
    GizmoDragState next{};
    next.Mode = mode;
    next.Axis = axis;
    next.Center = center;
    next.StartPosition = objectPosition;
    next.StartRotation = Normalize(objectRotation);

    Vec3 hit{};
    if (mode == GizmoMode::Translate) {
        Vec3 toCamera = cameraPosition - center;
        Vec3 normal = toCamera - direction * Dot(toCamera, direction);
        if (LengthSquared(normal) <= kEpsilon) normal = Perpendicular(direction);
        next.PlaneNormal = Normalize(normal);
        if (!IntersectRayPlane(rayOrigin, rayDirection, center, next.PlaneNormal, hit)) {
            return false;
        }
        next.StartProjection = Dot(hit - center, direction);
    } else {
        next.PlaneNormal = direction;
        if (!IntersectRayPlane(rayOrigin, rayDirection, center, direction, hit)) {
            return false;
        }
        next.StartVector = hit - center;
        if (LengthSquared(next.StartVector) <= kEpsilon * kEpsilon) return false;
    }

    next.Active = true;
    drag = next;
    return true;
}

bool UpdateGizmoDrag(GizmoDragState& drag, const Vec3& rayOrigin,
    const Vec3& rayDirection, Vec3& objectPosition, Quat& objectRotation) {
    if (!drag.Active || drag.Axis == GizmoAxis::None) return false;
    Vec3 hit{};
    if (!IntersectRayPlane(rayOrigin, rayDirection, drag.Center, drag.PlaneNormal, hit)) {
        return false;
    }
    const Vec3 axis = GizmoAxisVector(drag.Axis);
    Vec3 nextPosition = drag.StartPosition;
    Quat nextRotation = drag.StartRotation;
    if (drag.Mode == GizmoMode::Translate) {
        const float projection = Dot(hit - drag.Center, axis);
        nextPosition += axis * (projection - drag.StartProjection);
    } else {
        const Vec3 currentVector = hit - drag.Center;
        if (LengthSquared(currentVector) <= kEpsilon * kEpsilon) return false;
        const float rawAngle = std::atan2(
            Dot(axis, Cross(drag.StartVector, currentVector)),
            Dot(drag.StartVector, currentVector));
        drag.TotalAngle += WrapAngle(rawAngle - drag.LastAngle);
        drag.LastAngle = rawAngle;
        nextRotation = Normalize(FromAxisAngle(axis, drag.TotalAngle) * drag.StartRotation);
    }
    objectPosition = nextPosition;
    objectRotation = nextRotation;
    return true;
}

float DistanceSquaredToSegment(const Vec2& point, const Vec2& start, const Vec2& end) {
    const Vec2 segment = end - start;
    const float lengthSquared = segment.x * segment.x + segment.y * segment.y;
    const Vec2 offset = point - start;
    const float t = lengthSquared > kEpsilon
        ? Saturate((offset.x * segment.x + offset.y * segment.y) / lengthSquared)
        : 0.0f;
    const float x = offset.x - segment.x * t;
    const float y = offset.y - segment.y * t;
    return x * x + y * y;
}

int HitTestGizmoSegments(const Vec2& point,
    const std::array<GizmoScreenSegment, 3>& segments, float thresholdPixels) {
    const float threshold = std::max(0.0f, thresholdPixels);
    float bestDistance = threshold * threshold;
    int bestAxis = static_cast<int>(GizmoAxis::None);
    for (std::size_t index = 0; index < segments.size(); ++index) {
        if (!segments[index].Visible) continue;
        const float distance = DistanceSquaredToSegment(
            point, segments[index].Start, segments[index].End);
        if (distance <= bestDistance) {
            bestDistance = distance;
            bestAxis = static_cast<int>(index);
        }
    }
    return bestAxis;
}

} // namespace astra
