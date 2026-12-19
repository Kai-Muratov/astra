#include "editor/GizmoMath.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

bool Near(float left, float right, float tolerance = 1.0e-4f) {
    return std::fabs(left - right) <= tolerance;
}

bool Near(const astra::Vec2& left, const astra::Vec2& right, float tolerance = 1.0e-4f) {
    return Near(left.x, right.x, tolerance) && Near(left.y, right.y, tolerance);
}

bool Near(const astra::Vec3& left, const astra::Vec3& right, float tolerance = 1.0e-4f) {
    return Near(left.x, right.x, tolerance) && Near(left.y, right.y, tolerance) &&
        Near(left.z, right.z, tolerance);
}

bool Near(const astra::Quat& left, const astra::Quat& right, float tolerance = 1.0e-4f) {
    return Near(std::fabs(astra::Dot(left, right)), 1.0f, tolerance);
}

astra::Vec3 RayThrough(const astra::Vec3& camera, const astra::Vec3& target,
    astra::Vec3& origin) {
    origin = camera;
    return astra::Normalize(target - camera);
}

} // namespace

int main() {
    using namespace astra;
    int failures = 0;
    auto expect = [&](bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };

    Camera camera;
    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {};
    camera.Up = {0.0f, 1.0f, 0.0f};
    camera.FieldOfViewDegrees = 90.0f;
    camera.AspectRatio = 1.0f;
    camera.NearPlane = 0.1f;
    camera.FarPlane = 100.0f;

    Vec2 screen{};
    expect(ProjectWorldToScreen(camera, {}, {10.0f, 20.0f}, {100.0f, 100.0f}, screen) &&
        Near(screen, {60.0f, 70.0f}), "world origin projects to the viewport center with offset");
    expect(ProjectWorldToScreen(camera, {1.0f, 0.0f, 0.0f}, {}, {100.0f, 100.0f}, screen) &&
        Near(screen, {40.0f, 50.0f}), "projection preserves RH camera handedness and view/projection order");
    expect(!ProjectWorldToScreen(camera, {0.0f, 0.0f, -6.0f}, {}, {100.0f, 100.0f}, screen),
        "points behind the camera are not projected");

    Vec3 rayOrigin{};
    Vec3 rayDirection{};
    expect(ScreenPointToRay(camera, {50.0f, 50.0f}, {}, {100.0f, 100.0f},
        rayOrigin, rayDirection) && Near(rayDirection, {0.0f, 0.0f, 1.0f}) &&
        Near(rayOrigin, {0.0f, 0.0f, -4.9f}),
        "center screen ray starts at the near plane and follows camera forward");
    const Vec3 worldPoint{1.0f, 2.0f, 0.0f};
    expect(ProjectWorldToScreen(camera, worldPoint, {10.0f, 20.0f}, {200.0f, 100.0f}, screen) &&
        ScreenPointToRay(camera, screen, {10.0f, 20.0f}, {200.0f, 100.0f},
            rayOrigin, rayDirection), "projected point can be converted back to a ray");
    Vec3 hit{};
    expect(IntersectRayPlane(rayOrigin, rayDirection, {}, {0.0f, 0.0f, 1.0f}, hit) &&
        Near(hit, worldPoint), "screen-ray/plane round trip recover the original world point");
    expect(!IntersectRayPlane({0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f},
        {}, {0.0f, 0.0f, 1.0f}, hit), "ray parallel to a plane is rejected");
    expect(!IntersectRayPlane({0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f},
        {}, {0.0f, 0.0f, 1.0f}, hit), "plane intersection behind the ray is rejected");
    expect(!ScreenPointToRay(camera, {50.0f, 50.0f}, {}, {0.0f, 100.0f},
        rayOrigin, rayDirection), "empty viewport dimensions cannot produce a screen ray");

    expect(Near(DistanceSquaredToSegment({5.0f, 5.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}), 25.0f),
        "segment distance measures the perpendicular interior hit");
    expect(Near(DistanceSquaredToSegment({-3.0f, 4.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}), 25.0f),
        "segment distance clamps to the start endpoint");
    expect(Near(DistanceSquaredToSegment({3.0f, 4.0f}, {1.0f, 1.0f}, {1.0f, 1.0f}), 13.0f),
        "degenerate screen segment behaves as a point");
    std::array<GizmoScreenSegment, 3> segments{};
    segments[0] = {{0.0f, 0.0f}, {100.0f, 0.0f}, true};
    segments[1] = {{0.0f, 0.0f}, {0.0f, 100.0f}, true};
    segments[2] = {{0.0f, 0.0f}, {100.0f, 100.0f}, false};
    expect(HitTestGizmoSegments({80.0f, 3.0f}, segments, 8.0f) == 0,
        "translate hit testing selects the closest visible axis");
    expect(HitTestGizmoSegments({3.0f, 80.0f}, segments, 8.0f) == 1,
        "translate hit testing distinguishes the second axis");
    expect(HitTestGizmoSegments({50.0f, 50.0f}, segments, 2.0f) == -1,
        "invisible rings/axes and points outside the threshold do not hit");

    expect(Near(GizmoAxisVector(GizmoAxis::X), {1.0f, 0.0f, 0.0f}) &&
        Near(GizmoAxisVector(GizmoAxis::Y), {0.0f, 1.0f, 0.0f}) &&
        Near(GizmoAxisVector(GizmoAxis::Z), {0.0f, 0.0f, 1.0f}) &&
        Near(GizmoAxisVector(GizmoAxis::None), {}),
        "gizmo axes have stable world directions");

    GizmoDragState drag{};
    const Vec3 translateCamera{0.0f, 0.0f, 5.0f};
    rayDirection = RayThrough(translateCamera, {}, rayOrigin);
    const Quat initialRotation = FromAxisAngle({1.0f, 0.0f, 0.0f}, Radians(25.0f));
    expect(BeginGizmoDrag(drag, GizmoMode::Translate, GizmoAxis::X, {},
        {2.0f, 3.0f, 4.0f}, initialRotation, rayOrigin, rayDirection, translateCamera) && drag.Active,
        "translate drag begins on a camera-facing plane containing the axis");
    rayDirection = RayThrough(translateCamera, {2.0f, 0.0f, 0.0f}, rayOrigin);
    Vec3 outputPosition{};
    Quat outputRotation{};
    expect(UpdateGizmoDrag(drag, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputPosition, {4.0f, 3.0f, 4.0f}) && Near(outputRotation, initialRotation),
        "translate applies only signed axis movement and preserves rotation");
    rayDirection = RayThrough(translateCamera, {-1.0f, 0.0f, 0.0f}, rayOrigin);
    expect(UpdateGizmoDrag(drag, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputPosition, {1.0f, 3.0f, 4.0f}),
        "translate supports negative movement from the same initial grab point");
    const Vec3 offAxisCenter{1.0f, 2.0f, 3.0f};
    const Vec3 offAxisCamera{5.0f, 4.0f, -4.0f};
    GizmoDragState offAxisTranslate{};
    rayDirection = RayThrough(offAxisCamera, offAxisCenter, rayOrigin);
    expect(BeginGizmoDrag(offAxisTranslate, GizmoMode::Translate, GizmoAxis::Z,
        offAxisCenter, {-2.0f, 0.0f, 5.0f}, Quat::Identity(),
        rayOrigin, rayDirection, offAxisCamera), "off-axis Z translate drag begins");
    rayDirection = RayThrough(offAxisCamera, offAxisCenter + Vec3{0.0f, 0.0f, 2.0f}, rayOrigin);
    expect(UpdateGizmoDrag(offAxisTranslate, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputPosition, {-2.0f, 0.0f, 7.0f}),
        "off-axis translate preserves the initial object offset and moves only along Z");

    GizmoDragState parallelTranslate{};
    rayDirection = RayThrough(translateCamera, {}, rayOrigin);
    expect(!BeginGizmoDrag(parallelTranslate, GizmoMode::Translate, GizmoAxis::Z, {}, {},
        Quat::Identity(), rayOrigin, rayDirection, translateCamera),
        "looking exactly down a translate axis has no unique drag-plane intersection");
    drag.Active = false;
    expect(!BeginGizmoDrag(drag, GizmoMode::Translate, GizmoAxis::None, {}, {},
        Quat::Identity(), rayOrigin, rayDirection, translateCamera),
        "empty axis cannot begin a drag");

    GizmoDragState rotate{};
    const Vec3 rotateCamera{0.0f, 0.0f, 5.0f};
    rayDirection = RayThrough(rotateCamera, {1.0f, 0.0f, 0.0f}, rayOrigin);
    expect(BeginGizmoDrag(rotate, GizmoMode::Rotate, GizmoAxis::Z, {},
        {2.0f, 3.0f, 4.0f}, Quat::Identity(), rayOrigin, rayDirection, rotateCamera),
        "rotation drag begins on the plane perpendicular to its axis");
    rayDirection = RayThrough(rotateCamera, {0.0f, 1.0f, 0.0f}, rayOrigin);
    expect(UpdateGizmoDrag(rotate, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputPosition, {2.0f, 3.0f, 4.0f}) &&
        Near(outputRotation, FromAxisAngle({0.0f, 0.0f, 1.0f}, Radians(90.0f))),
        "rotation applies signed world-axis angle and preserves object position");

    GizmoDragState offAxisRotate{};
    rayDirection = RayThrough(offAxisCamera, offAxisCenter + Vec3{0.0f, 0.0f, 2.0f}, rayOrigin);
    expect(BeginGizmoDrag(offAxisRotate, GizmoMode::Rotate, GizmoAxis::Y,
        offAxisCenter, offAxisCenter, Quat::Identity(),
        rayOrigin, rayDirection, offAxisCamera), "off-axis Y rotation drag begins");
    rayDirection = RayThrough(offAxisCamera, offAxisCenter + Vec3{2.0f, 0.0f, 0.0f}, rayOrigin);
    expect(UpdateGizmoDrag(offAxisRotate, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputPosition, offAxisCenter) &&
        Near(outputRotation, FromAxisAngle({0.0f, 1.0f, 0.0f}, Radians(90.0f))),
        "off-axis rotation uses the selected world axis rather than camera axes");

    GizmoDragState composed{};
    rayDirection = RayThrough(rotateCamera, {1.0f, 0.0f, 0.0f}, rayOrigin);
    expect(BeginGizmoDrag(composed, GizmoMode::Rotate, GizmoAxis::Z, {}, {},
        initialRotation, rayOrigin, rayDirection, rotateCamera), "composed rotation drag begins");
    rayDirection = RayThrough(rotateCamera, {0.0f, 1.0f, 0.0f}, rayOrigin);
    const Quat expected = Normalize(FromAxisAngle({0.0f, 0.0f, 1.0f}, Radians(90.0f)) * initialRotation);
    expect(UpdateGizmoDrag(composed, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(outputRotation, expected), "world-axis delta composes on the left of the initial rotation");

    GizmoDragState wrapped{};
    rayDirection = RayThrough(rotateCamera, {1.0f, 0.0f, 0.0f}, rayOrigin);
    expect(BeginGizmoDrag(wrapped, GizmoMode::Rotate, GizmoAxis::Z, {}, {},
        Quat::Identity(), rayOrigin, rayDirection, rotateCamera), "angle wrapping drag begins");
    const float angle179 = Radians(179.0f);
    rayDirection = RayThrough(rotateCamera,
        {std::cos(angle179), std::sin(angle179), 0.0f}, rayOrigin);
    expect(UpdateGizmoDrag(wrapped, rayOrigin, rayDirection, outputPosition, outputRotation),
        "first angle near the branch cut updates");
    const float angle181 = Radians(181.0f);
    rayDirection = RayThrough(rotateCamera,
        {std::cos(angle181), std::sin(angle181), 0.0f}, rayOrigin);
    expect(UpdateGizmoDrag(wrapped, rayOrigin, rayDirection, outputPosition, outputRotation) &&
        Near(wrapped.TotalAngle, angle181) &&
        Near(outputRotation, FromAxisAngle({0.0f, 0.0f, 1.0f}, angle181)),
        "crossing atan2 branch cut accumulates 181 degrees instead of jumping to minus 179");

    GizmoDragState invalid{};
    rayDirection = RayThrough(rotateCamera, {}, rayOrigin);
    expect(!BeginGizmoDrag(invalid, GizmoMode::Rotate, GizmoAxis::Z, {}, {},
        Quat::Identity(), rayOrigin, rayDirection, rotateCamera) && !invalid.Active,
        "rotation grab at the singular center is rejected");
    outputPosition = {7.0f, 8.0f, 9.0f};
    outputRotation = initialRotation;
    rayDirection = {1.0f, 0.0f, 0.0f};
    expect(!UpdateGizmoDrag(rotate, {0.0f, 0.0f, 5.0f}, rayDirection,
        outputPosition, outputRotation) && Near(outputPosition, {7.0f, 8.0f, 9.0f}) &&
        Near(outputRotation, initialRotation),
        "failed drag update leaves the last valid transform untouched");

    if (failures == 0) std::cout << "All gizmo math tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
