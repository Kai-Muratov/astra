#pragma once

#include "core/Math.h"
#include "scene/Camera.h"

namespace astra {

struct EditorCameraInput {
    float DeltaTime = 0.0f;
    Vec2 MouseDelta{};
    float WheelDelta = 0.0f; // Normalized ImGui-style detents: 1.0 is one wheel notch.
    bool Fly = false;       // RMB: mouse look; WASD/QE also work without RMB.
    bool Orbit = false;     // Alt+LMB around Target.
    bool Pan = false;       // MMB.
    bool MoveForward = false;
    bool MoveBackward = false;
    bool MoveLeft = false;
    bool MoveRight = false;
    bool MoveDown = false;
    bool MoveUp = false;
    bool Fast = false;
};

struct EditorCameraSettings {
    float MoveSpeed = 4.0f;
    float FastMultiplier = 4.0f;
    float MouseSensitivity = 0.005f;
    float MinDistance = 0.05f;
    float MaxDistance = 2000.0f;
};

class EditorCameraController {
public:
    static void Update(Camera& camera, const EditorCameraInput& input,
        const EditorCameraSettings& settings = {});
    static void Focus(Camera& camera, const Vec3& center, float radius,
        const EditorCameraSettings& settings = {});
};

class EditorCameraFlight {
public:
    void Start(const Camera& camera, const Vec3& center, float radius,
        const EditorCameraSettings& settings = {}, float durationSeconds = 0.45f);
    bool Update(Camera& camera, float deltaTime);
    void Cancel() { m_active = false; }
    bool Active() const { return m_active; }

private:
    Vec3 m_startPosition{};
    Vec3 m_endPosition{};
    Vec3 m_startForward{0.0f, 0.0f, -1.0f};
    Vec3 m_endForward{0.0f, 0.0f, -1.0f};
    float m_startLookDistance = 1.0f;
    float m_endLookDistance = 1.0f;
    float m_elapsed = 0.0f;
    float m_duration = 0.45f;
    bool m_active = false;
};

} // namespace astra
