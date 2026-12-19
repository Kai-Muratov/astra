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

Vec3 InterpolateDirection(const Vec3& start, const Vec3& end, float t) {
    const Vec3 a = Normalize(start);
    const Vec3 b = Normalize(end);
    const float cosine = std::max(-1.0f, std::min(1.0f, Dot(a, b)));
    if (cosine > 0.9995f) return Normalize(Lerp(a, b, t));
    if (cosine < -0.9995f) {
        // Opposite directions have no unique shortest arc. Pick a stable
        // perpendicular axis instead of normalizing a zero cross product.
        const Vec3 helper = std::fabs(a.x) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
        const Vec3 axis = Normalize(Cross(a, helper));
        return RotationQuaternion(FromAxisAngle(axis, kPi * t)).TransformVector(a);
    }
    const float angle = std::acos(cosine);
    const float sine = std::sin(angle);
    return Normalize(a * (std::sin((1.0f - t) * angle) / sine) +
        b * (std::sin(t * angle) / sine));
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

void EditorCameraFlight::Start(const Camera& camera, const Vec3& center, float radius,
    const EditorCameraSettings& settings, float durationSeconds) {
    Camera destination = camera;
    EditorCameraController::Focus(destination, center, radius, settings);
    const float distance = Length(destination.Position - center);
    Vec3 offset = camera.Position - center;
    if (LengthSquared(offset) > kEpsilon) {
        // Approach from the camera's current side of the object. Preserving
        // the old forward unconditionally could fly through the model when
        // the double-clicked object is behind the camera.
        destination.Position = center + Normalize(offset) * distance;
    }
    destination.Target = center;

    m_startPosition = camera.Position;
    m_endPosition = destination.Position;
    m_startForward = camera.Forward();
    m_endForward = destination.Forward();
    if (LengthSquared(m_startForward) < kEpsilon) m_startForward = {0.0f, 0.0f, -1.0f};
    if (LengthSquared(m_endForward) < kEpsilon) m_endForward = m_startForward;
    m_startLookDistance = std::max(settings.MinDistance, Length(camera.Target - camera.Position));
    m_endLookDistance = std::max(settings.MinDistance, Length(destination.Target - destination.Position));
    m_elapsed = 0.0f;
    m_duration = std::max(0.01f, durationSeconds);
    m_active = true;
}

bool EditorCameraFlight::Update(Camera& camera, float deltaTime) {
    if (!m_active) return false;
    m_elapsed += std::max(0.0f, deltaTime);
    const float linear = Saturate(m_elapsed / m_duration);
    const float eased = linear * linear * (3.0f - 2.0f * linear);
    camera.Position = Lerp(m_startPosition, m_endPosition, eased);
    const Vec3 forward = InterpolateDirection(m_startForward, m_endForward, eased);
    const float lookDistance = Lerp(m_startLookDistance, m_endLookDistance, eased);
    camera.Target = camera.Position + forward * lookDistance;
    if (linear >= 1.0f) m_active = false;
    return true;
}

} // namespace astra
