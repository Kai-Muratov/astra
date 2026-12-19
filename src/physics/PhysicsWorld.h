#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "core/Math.h"

namespace astra {

enum class PhysicsShape { Box, Sphere };
enum class PhysicsMotion { Static, Dynamic };

struct PhysicsWorldConfig {
    Vec3 Gravity{0.0f, -9.81f, 0.0f};
    std::uint32_t MaxBodies = 1024;
    std::uint32_t MaxBodyPairs = 1024;
    std::uint32_t MaxContactConstraints = 1024;
};

struct PhysicsBodyDesc {
    PhysicsShape Shape = PhysicsShape::Box;
    // Box half extents and sphere radius are already in world units. Callers
    // apply object scale when building this descriptor.
    Vec3 HalfExtents{0.5f, 0.5f, 0.5f};
    float Radius = 0.5f;
    PhysicsMotion Motion = PhysicsMotion::Dynamic;
    Vec3 Position{};
    Quat Rotation = Quat::Identity();
    float Mass = 1.0f;
    float Friction = 0.5f;
    float Restitution = 0.0f;
    float LinearDamping = 0.05f;
    float AngularDamping = 0.05f;
    Vec3 LinearVelocity{};
    Vec3 AngularVelocity{};
    bool AllowSleeping = true;
};

struct PhysicsBodyHandle {
    std::uint32_t Index = 0xffffffffu;
    std::uint32_t Generation = 0;

    bool IsValid() const { return Index != 0xffffffffu && Generation != 0; }
    friend bool operator==(const PhysicsBodyHandle& left, const PhysicsBodyHandle& right) {
        return left.Index == right.Index && left.Generation == right.Generation;
    }
    friend bool operator!=(const PhysicsBodyHandle& left, const PhysicsBodyHandle& right) {
        return !(left == right);
    }
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(const PhysicsWorldConfig& config = {});
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    PhysicsBodyHandle AddBody(const PhysicsBodyDesc& desc, std::string& error);
    bool RemoveBody(PhysicsBodyHandle handle);
    void Clear();
    std::size_t BodyCount() const;

    // The caller owns Play/Pause policy. Step only advances when explicitly
    // called, using one or more collision iterations for larger bounded deltas.
    bool Step(float deltaSeconds, std::string& error);

    bool GetTransform(PhysicsBodyHandle handle, Vec3& position, Quat& rotation) const;
    bool SetTransform(PhysicsBodyHandle handle, const Vec3& position, const Quat& rotation);
    bool GetVelocity(PhysicsBodyHandle handle, Vec3& linear, Vec3& angular) const;
    // Wakes every non-static body after external collider/transform edits so
    // sleeping objects respond to removed or moved support.
    void WakeAll();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace astra
