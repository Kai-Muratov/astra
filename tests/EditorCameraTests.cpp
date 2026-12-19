#include "editor/EditorCamera.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
int failures = 0;
void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
bool Near(float a, float b, float epsilon = 1.0e-4f) { return std::fabs(a - b) <= epsilon; }
bool Near(const astra::Vec3& a, const astra::Vec3& b, float epsilon = 1.0e-4f) {
    return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
}
}

int main() {
    using namespace astra;
    Camera camera;
    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    camera.Up = {0.0f, 1.0f, 0.0f};

    EditorCameraInput input;
    input.DeltaTime = 0.1f;
    input.MoveForward = true;
    EditorCameraController::Update(camera, input);
    Expect(Near(camera.Position, {0.0f, 0.0f, -4.6f}), "W translates camera position forward");
    Expect(Near(camera.Target, {0.0f, 0.0f, 0.4f}), "W translates target by the same vector");
    Expect(Near(camera.Forward(), {0.0f, 0.0f, 1.0f}), "W preserves view direction");
    Expect(Near(Length(camera.Position - camera.Target), 5.0f), "W preserves target distance");

    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    input = {};
    input.DeltaTime = 0.1f;
    input.MoveForward = true;
    input.MoveRight = true;
    EditorCameraController::Update(camera, input);
    Expect(Near(Length(camera.Position - Vec3{0.0f, 0.0f, -5.0f}), 0.4f),
        "diagonal movement is normalized to speed * time");

    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    input = {};
    input.Fly = true;
    input.MouseDelta = {100.0f, -50.0f};
    EditorCameraController::Update(camera, input);
    Expect(Near(camera.Position, {0.0f, 0.0f, -5.0f}), "fly mouse-look does not translate position");
    Expect(camera.Forward().x < -0.1f && camera.Forward().y > 0.1f,
        "fly mouse-look turns right and up");
    Expect(Near(Length(camera.Position - camera.Target), 5.0f), "fly mouse-look preserves target distance");

    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    input = {};
    input.Orbit = true;
    input.MouseDelta = {100.0f, 0.0f};
    EditorCameraController::Update(camera, input);
    Expect(Near(camera.Target, {0.0f, 0.0f, 0.0f}), "orbit keeps target fixed");
    Expect(Near(Length(camera.Position - camera.Target), 5.0f), "orbit preserves radius");
    Expect(!Near(camera.Position, {0.0f, 0.0f, -5.0f}), "orbit moves camera around target");

    const Vec3 beforePanPosition = camera.Position;
    const Vec3 beforePanTarget = camera.Target;
    input = {};
    input.Pan = true;
    input.MouseDelta = {20.0f, 10.0f};
    EditorCameraController::Update(camera, input);
    Expect(Near(camera.Position - beforePanPosition, camera.Target - beforePanTarget),
        "pan translates position and target together");

    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    input = {};
    input.WheelDelta = 1.0f;
    EditorCameraController::Update(camera, input);
    Expect(Near(Length(camera.Position - camera.Target), 4.5f),
        "one normalized ImGui wheel detent zooms toward target");
    Expect(Near(camera.Target, {0.0f, 0.0f, 0.0f}), "wheel zoom keeps target fixed");

    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    input.WheelDelta = -1.0f;
    EditorCameraController::Update(camera, input);
    Expect(Near(Length(camera.Position - camera.Target), 5.0f / 0.9f),
        "negative normalized wheel detent zooms away from target");

    EditorCameraController::Focus(camera, {2.0f, 1.0f, 3.0f}, 2.0f);
    Expect(Near(camera.Target, {2.0f, 1.0f, 3.0f}), "focus centers target on selection");
    Expect(Near(Length(camera.Position - camera.Target), 5.0f), "focus chooses radius-based distance");

    camera.Position = {0.0f, 0.0f, -10.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    EditorCameraFlight flight;
    flight.Start(camera, {0.0f, 0.0f, 20.0f}, 2.0f, {}, 0.5f);
    Expect(flight.Active(), "double-click focus starts an active camera flight");
    Expect(Near(camera.Position, {0.0f, 0.0f, -10.0f}), "starting a flight does not teleport the camera");
    Expect(flight.Update(camera, 0.25f), "half-finished flight updates the camera");
    Expect(Near(camera.Position, {0.0f, 0.0f, 2.5f}), "flight eases position toward the object");
    Expect(Near(Length(camera.Target - camera.Position), 7.5f),
        "flight preserves a positive look distance while turning");
    Expect(Near(Length(camera.Forward()), 1.0f), "flight keeps a normalized view direction");
    Expect(flight.Update(camera, 0.25f) && !flight.Active(), "flight applies its final pose and finishes");
    Expect(!flight.Update(camera, 0.0f), "finished flight no longer updates the camera");
    Expect(Near(camera.Position, {0.0f, 0.0f, 15.0f}), "flight approaches the requested object");
    Expect(Near(camera.Target, {0.0f, 0.0f, 20.0f}), "finished flight targets the object center");
    Expect(Near(Length(camera.Position - camera.Target), 5.0f), "finished flight uses focus distance");

    camera.Position = {0.0f, 0.0f, -10.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    flight.Start(camera, {0.0f, 0.0f, -20.0f}, 2.0f, {}, 0.5f);
    flight.Update(camera, 0.25f);
    Expect(Near(Length(camera.Position - Vec3{0.0f, 0.0f, -20.0f}), 7.5f),
        "object behind the camera is approached from the current side");
    Expect(Near(Length(camera.Forward()), 1.0f) && Length(camera.Target - camera.Position) > 0.1f,
        "180-degree flight never collapses position and target");
    flight.Update(camera, 0.25f);
    Expect(Near(camera.Target, {0.0f, 0.0f, -20.0f}), "180-degree flight finishes on the object");
    Expect(camera.Forward().z < -0.99f, "180-degree flight turns toward an object behind the camera");

    const Vec3 beforeCancel = camera.Position;
    flight.Start(camera, {5.0f, 2.0f, 1.0f}, 1.0f);
    flight.Cancel();
    Expect(!flight.Active() && !flight.Update(camera, 0.1f), "manual input can cancel a camera flight");
    Expect(Near(camera.Position, beforeCancel), "cancelled flight does not move the camera");

    if (failures == 0) std::cout << "All editor camera tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
