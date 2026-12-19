#include "physics/ScenePhysicsRuntime.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "scene/ScenePhysics.h"

namespace astra {
namespace {

constexpr std::size_t kNotFound = std::numeric_limits<std::size_t>::max();
constexpr float kMaximumStep = 1.0f / 30.0f;

bool IsFinite(float value) { return std::isfinite(value); }
bool IsFinite(const Vec3& value) {
    return IsFinite(value.x) && IsFinite(value.y) && IsFinite(value.z);
}
bool IsFinite(const Quat& value) {
    return IsFinite(value.x) && IsFinite(value.y) && IsFinite(value.z) && IsFinite(value.w);
}
bool Same(const Vec3& left, const Vec3& right) {
    return left.x == right.x && left.y == right.y && left.z == right.z;
}
bool Same(const Quat& left, const Quat& right) {
    return left.x == right.x && left.y == right.y && left.z == right.z && left.w == right.w;
}
bool Same(const ScenePhysicsData& left, const ScenePhysicsData& right) {
    return left.Enabled == right.Enabled && left.Shape == right.Shape &&
        left.Motion == right.Motion && Same(left.HalfExtents, right.HalfExtents) &&
        left.Radius == right.Radius && left.Mass == right.Mass &&
        left.Friction == right.Friction && left.Restitution == right.Restitution &&
        left.LinearDamping == right.LinearDamping &&
        left.AngularDamping == right.AngularDamping &&
        left.AllowSleeping == right.AllowSleeping;
}

Vec3 Abs(const Vec3& value) {
    return {std::fabs(value.x), std::fabs(value.y), std::fabs(value.z)};
}

bool MakeBodyDesc(const SceneObject& object, PhysicsBodyDesc& desc, std::string& error) {
    error.clear();
    if (!ValidateScenePhysics(object.Physics, error)) return false;
    const Vec3 scale = Abs(object.GetScale());
    if (!IsFinite(object.GetPosition()) || !IsFinite(object.GetRotation()) ||
        !IsFinite(scale) || Dot(object.GetRotation(), object.GetRotation()) <= kEpsilon ||
        scale.x <= 0.0f || scale.y <= 0.0f || scale.z <= 0.0f) {
        error = "Object transform and scale must be finite; scale and rotation must be non-zero";
        return false;
    }

    desc.Shape = object.Physics.Shape;
    desc.Motion = object.Physics.Motion;
    desc.Position = object.GetPosition();
    // SceneObject already owns a normalized rotation. Keep the binding in the
    // same canonical scene space; PhysicsWorld normalizes at the Jolt boundary.
    desc.Rotation = object.GetRotation();
    desc.Mass = object.Physics.Mass;
    desc.Friction = object.Physics.Friction;
    desc.Restitution = object.Physics.Restitution;
    desc.LinearDamping = object.Physics.LinearDamping;
    desc.AngularDamping = object.Physics.AngularDamping;
    desc.AllowSleeping = object.Physics.AllowSleeping;
    if (desc.Shape == PhysicsShape::Box) {
        desc.HalfExtents = object.Physics.HalfExtents * scale;
        if (!IsFinite(desc.HalfExtents) || desc.HalfExtents.x <= 0.0f ||
            desc.HalfExtents.y <= 0.0f || desc.HalfExtents.z <= 0.0f) {
            error = "Scaled box half extents must be finite and greater than zero";
            return false;
        }
    } else {
        const float largest = std::max(scale.x, std::max(scale.y, scale.z));
        const float tolerance = largest * 1.0e-5f;
        if (std::fabs(scale.x - scale.y) > tolerance ||
            std::fabs(scale.x - scale.z) > tolerance ||
            std::fabs(scale.y - scale.z) > tolerance) {
            error = "Sphere physics requires uniform object scale";
            return false;
        }
        desc.Radius = object.Physics.Radius * largest;
        if (!IsFinite(desc.Radius) || desc.Radius <= 0.0f) {
            error = "Scaled sphere radius must be finite and greater than zero";
            return false;
        }
    }
    return true;
}

} // namespace

struct ScenePhysicsRuntime::Impl {
    struct Binding {
        std::shared_ptr<SceneObject> Object;
        PhysicsBodyHandle Handle;
        ScenePhysicsData Properties;
        Vec3 Position{};
        Quat Rotation = Quat::Identity();
        Vec3 Scale{1.0f, 1.0f, 1.0f};
    };

    struct DesiredBody {
        std::shared_ptr<SceneObject> Object;
        PhysicsBodyDesc Desc;
        ScenePhysicsData Properties;
        Vec3 Scale{};
    };

    struct RebuildRequest {
        std::size_t DesiredIndex = 0;
        Vec3 LinearVelocity{};
        Vec3 AngularVelocity{};
    };

    explicit Impl(const PhysicsWorldConfig& config) : Config(config) {}

    std::size_t FindDesired(const std::vector<DesiredBody>& desired,
        const SceneObject* object) const {
        for (std::size_t index = 0; index < desired.size(); ++index) {
            if (desired[index].Object.get() == object) return index;
        }
        return kNotFound;
    }

    std::size_t FindBinding(const SceneObject* object) const {
        for (std::size_t index = 0; index < Bindings.size(); ++index) {
            if (Bindings[index].Object.get() == object) return index;
        }
        return kNotFound;
    }

    Binding MakeBinding(const DesiredBody& desired, PhysicsBodyHandle handle) const {
        Binding binding;
        binding.Object = desired.Object;
        binding.Handle = handle;
        binding.Properties = desired.Properties;
        binding.Position = desired.Desc.Position;
        binding.Rotation = desired.Desc.Rotation;
        binding.Scale = desired.Scale;
        return binding;
    }

    bool AddBinding(const DesiredBody& desired, const Vec3& linear,
        const Vec3& angular, std::string& error) {
        PhysicsBodyDesc desc = desired.Desc;
        desc.LinearVelocity = linear;
        desc.AngularVelocity = angular;
        const PhysicsBodyHandle handle = World->AddBody(desc, error);
        if (!handle.IsValid()) {
            error = "Object '" + desired.Object->Name() + "': " + error;
            return false;
        }
        WakeRequested = true;
        Bindings.push_back(MakeBinding(desired, handle));
        return true;
    }

    bool Synchronize(Scene& scene, std::string& error) {
        error.clear();
        std::vector<DesiredBody> desired;
        for (const auto& object : scene.Objects) {
            if (!object || !object->Physics.Enabled) continue;
            DesiredBody body;
            body.Object = object;
            body.Properties = object->Physics;
            body.Scale = object->GetScale();
            if (!MakeBodyDesc(*object, body.Desc, error)) {
                error = "Object '" + object->Name() + "': " + error;
                return false;
            }
            desired.push_back(std::move(body));
        }

        std::vector<RebuildRequest> rebuilds;
        for (std::size_t index = 0; index < Bindings.size();) {
            Binding& binding = Bindings[index];
            const std::size_t desiredIndex = FindDesired(desired, binding.Object.get());
            const bool rebuild = desiredIndex != kNotFound &&
                (!Same(binding.Properties, desired[desiredIndex].Properties) ||
                 !Same(binding.Scale, desired[desiredIndex].Scale));
            if (desiredIndex == kNotFound || rebuild) {
                if (rebuild) {
                    RebuildRequest request;
                    request.DesiredIndex = desiredIndex;
                    if (!World->GetVelocity(binding.Handle, request.LinearVelocity,
                            request.AngularVelocity)) {
                        error = "Could not preserve velocity while rebuilding a physics body";
                        return false;
                    }
                    rebuilds.push_back(request);
                }
                World->RemoveBody(binding.Handle);
                WakeRequested = true;
                Bindings.erase(Bindings.begin() + static_cast<std::ptrdiff_t>(index));
                continue;
            }

            DesiredBody& desiredBody = desired[desiredIndex];
            if (!Same(binding.Position, desiredBody.Desc.Position) ||
                !Same(binding.Rotation, desiredBody.Desc.Rotation)) {
                if (!World->SetTransform(binding.Handle, desiredBody.Desc.Position,
                        desiredBody.Desc.Rotation)) {
                    error = "Could not update physics transform for object '" +
                        desiredBody.Object->Name() + "'";
                    return false;
                }
                binding.Position = desiredBody.Desc.Position;
                binding.Rotation = desiredBody.Desc.Rotation;
                WakeRequested = true;
            }
            ++index;
        }

        for (const RebuildRequest& request : rebuilds) {
            if (!AddBinding(desired[request.DesiredIndex], request.LinearVelocity,
                    request.AngularVelocity, error)) return false;
        }
        for (const DesiredBody& desiredBody : desired) {
            if (FindBinding(desiredBody.Object.get()) != kNotFound) continue;
            if (!AddBinding(desiredBody, {}, {}, error)) return false;
        }
        return true;
    }

    PhysicsWorldConfig Config;
    std::unique_ptr<PhysicsWorld> World;
    std::vector<Binding> Bindings;
    bool Playing = false;
    bool WakeRequested = false;
};

ScenePhysicsRuntime::ScenePhysicsRuntime(const PhysicsWorldConfig& config)
    : m_impl(std::make_unique<Impl>(config)) {
}

ScenePhysicsRuntime::~ScenePhysicsRuntime() = default;

void ScenePhysicsRuntime::SetPlaying(bool playing) { m_impl->Playing = playing; }
bool ScenePhysicsRuntime::IsPlaying() const { return m_impl->Playing; }

void ScenePhysicsRuntime::Reset() {
    m_impl->Bindings.clear();
    m_impl->World.reset();
    m_impl->Playing = false;
    m_impl->WakeRequested = false;
}

std::size_t ScenePhysicsRuntime::BodyCount() const {
    return m_impl->World ? m_impl->World->BodyCount() : 0;
}

bool ScenePhysicsRuntime::Step(Scene& scene, float deltaSeconds, std::string& error) {
    error.clear();
    if (!m_impl->Playing) return true;
    if (!IsFinite(deltaSeconds) || deltaSeconds < 0.0f || deltaSeconds > kMaximumStep) {
        error = "Physics step must be finite, non-negative and no greater than 1/30 second";
        return false;
    }
    try {
        if (!m_impl->World) m_impl->World = std::make_unique<PhysicsWorld>(m_impl->Config);
    } catch (const std::exception& exception) {
        error = std::string("Could not create physics world: ") + exception.what();
        return false;
    }
    if (!m_impl->Synchronize(scene, error)) return false;
    if (m_impl->WakeRequested) {
        m_impl->World->WakeAll();
        m_impl->WakeRequested = false;
    }
    if (!m_impl->World->Step(deltaSeconds, error)) return false;

    for (auto& binding : m_impl->Bindings) {
        if (binding.Properties.Motion != PhysicsMotion::Dynamic) continue;
        Vec3 position{};
        Quat rotation = Quat::Identity();
        if (!m_impl->World->GetTransform(binding.Handle, position, rotation)) {
            error = "Could not read back physics transform for object '" +
                binding.Object->Name() + "'";
            return false;
        }
        binding.Object->SetPosition(position);
        binding.Object->SetRotation(rotation);
        binding.Position = binding.Object->GetPosition();
        binding.Rotation = binding.Object->GetRotation();
    }
    return true;
}

} // namespace astra
