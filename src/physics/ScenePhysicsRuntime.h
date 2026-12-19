#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "physics/PhysicsWorld.h"
#include "scene/Scene.h"

namespace astra {

class ScenePhysicsRuntime {
public:
    explicit ScenePhysicsRuntime(const PhysicsWorldConfig& config = {});
    ~ScenePhysicsRuntime();

    ScenePhysicsRuntime(const ScenePhysicsRuntime&) = delete;
    ScenePhysicsRuntime& operator=(const ScenePhysicsRuntime&) = delete;

    // The world is created lazily on the first playing Step. Pause preserves
    // bodies and velocities for resume; Reset releases all simulation state.
    void SetPlaying(bool playing);
    bool IsPlaying() const;
    void Reset();
    std::size_t BodyCount() const;

    // Synchronizes structural/property/user-transform edits, advances Jolt once,
    // then writes dynamic transforms back to Scene. Outside Play this is a no-op.
    bool Step(Scene& scene, float deltaSeconds, std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace astra
