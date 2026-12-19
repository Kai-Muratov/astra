#include "editor/EditorCamera.h"

#include <algorithm>
#include <cmath>

namespace astra {
namespace {

Vec3 CameraRight(const Camera& camera, const Vec3& forward) {
    Vec3 right = Normalize(Cross(forward, camera.Up));
    if (LengthSquared(right) < kEpsilon) {
        right = Normalize(Cross(forward, {0.0f, 0.0f, 1.0f}));
    }
    return right;
}

float ClampRadius(float radius, const EditorCameraSettings& settings) {
    return std::max(settings.MinDistance, std::min(settings.MaxDistance, radius));
}

} // namespace

void EditorCameraController::Update(Camera& camera, const EditorCameraInput& input,
    const EditorCameraSettings& settings) {
    Vec3 forward = camera.Forward();
    if (LengthSquared(forward) < kEpsilon) forward = {0.0f, 0.0f, -1.0f};
    Vec3 right = CameraRight(camera, forward);
    Vec3 up = Normalize(Cross(right, forward));
    Vec3 offset = camera.Position - camera.Target;
    float radius = std::max(Length(offset), settings.MinDistance);

    if (input.Fly && (input.MouseDelta.x != 0.0f || input.MouseDelta.y != 0.0f)) {
        float yaw = std::atan2(forward.x, forward.z);
        float pitch = std::asin(std::max(-1.0f, std::min(1.0f, forward.y)));
        yaw -= input.MouseDelta.x * settings.MouseSensitivity;
        pitch -= input.MouseDelta.y * settings.MouseSensitivity;
        pitch = std::max(-1.45f, std::min(1.45f, pitch));
        const float horizontal = std::cos(pitch);
        forward = Normalize({horizontal * std::sin(yaw), std::sin(pitch), horizontal * std::cos(yaw)});
        right = CameraRight(camera, forward);
        up = Normalize(Cross(right, forward));
        camera.Target = camera.Position + forward * radius;
    } else if (input.Orbit && (input.MouseDelta.x != 0.0f || input.MouseDelta.y != 0.0f)) {
        float yaw = std::atan2(offset.x, offset.z);
        float pitch = std::asin(std::max(-1.0f, std::min(1.0f, offset.y / radius)));
        yaw -= input.MouseDelta.x * settings.MouseSensitivity;
        pitch += input.MouseDelta.y * settings.MouseSensitivity;
        pitch = std::max(-1.45f, std::min(1.45f, pitch));
        const float horizontal = radius * std::cos(pitch);
        offset = {horizontal * std::sin(yaw), radius * std::sin(pitch), horizontal * std::cos(yaw)};
        camera.Position = camera.Target + offset;
        forward = camera.Forward();
        right = CameraRight(camera, forward);
        up = Normalize(Cross(right, forward));
    } else if (input.Pan && (input.MouseDelta.x != 0.0f || input.MouseDelta.y != 0.0f)) {
        const float scale = radius * 0.0015f;
        const Vec3 movement = right * (-input.MouseDelta.x * scale) + up * (input.MouseDelta.y * scale);
        camera.Position += movement;
        camera.Target += movement;
    }

    const float deltaTime = std::max(0.0f, std::min(input.DeltaTime, 0.1f));
    float forwardAxis = (input.MoveForward ? 1.0f : 0.0f) - (input.MoveBackward ? 1.0f : 0.0f);
    float rightAxis = (input.MoveRight ? 1.0f : 0.0f) - (input.MoveLeft ? 1.0f : 0.0f);
    float upAxis = (input.MoveUp ? 1.0f : 0.0f) - (input.MoveDown ? 1.0f : 0.0f);
    const float axisLength = std::sqrt(forwardAxis * forwardAxis + rightAxis * rightAxis + upAxis * upAxis);
    if (axisLength > 1.0f) {
        forwardAxis /= axisLength;
        rightAxis /= axisLength;
        upAxis /= axisLength;
    }
    const float speed = settings.MoveSpeed * (input.Fast ? settings.FastMultiplier : 1.0f);
    const Vec3 movement = (forward * forwardAxis + right * rightAxis + camera.Up * upAxis) *
        (speed * deltaTime);
    // Translate both ends of the view ray. Changing only Position would turn
    // the camera toward a stale Target and feel like navigation is broken.
    camera.Position += movement;
    camera.Target += movement;

    if (input.WheelDelta != 0.0f) {
        const float steps = input.WheelDelta;
        if (input.Fly) {
            const Vec3 dolly = camera.Forward() * (steps * speed * 0.25f);
            camera.Position += dolly;
            camera.Target += dolly;
        } else {
            offset = camera.Position - camera.Target;
            radius = std::max(Length(offset), settings.MinDistance);
            const float newRadius = ClampRadius(radius * std::pow(0.9f, steps), settings);
            camera.Position = camera.Target + offset * (newRadius / radius);
        }
    }
}

void EditorCameraController::Focus(Camera& camera, const Vec3& center, float radius,
    const EditorCameraSettings& settings) {
    Vec3 forward = camera.Forward();
    if (LengthSquared(forward) < kEpsilon) forward = {0.0f, 0.0f, -1.0f};
    const float distance = ClampRadius(std::max(0.5f, radius * 2.5f), settings);
    camera.Target = center;
    camera.Position = center - forward * distance;
}

} // namespace astra
