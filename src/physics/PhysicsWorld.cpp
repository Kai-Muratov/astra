#include "physics/PhysicsWorld.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace astra {
namespace {

constexpr JPH::ObjectLayer kStaticLayer = 0;
constexpr JPH::ObjectLayer kDynamicLayer = 1;
constexpr JPH::BroadPhaseLayer::Type kStaticBroadPhase = 0;
constexpr JPH::BroadPhaseLayer::Type kDynamicBroadPhase = 1;
constexpr JPH::uint kBroadPhaseLayerCount = 2;
constexpr float kMaximumStep = 1.0f / 30.0f;

bool IsFinite(float value) { return std::isfinite(value); }
bool IsFinite(const Vec3& value) {
    return IsFinite(value.x) && IsFinite(value.y) && IsFinite(value.z);
}
bool IsFinite(const Quat& value) {
    return IsFinite(value.x) && IsFinite(value.y) && IsFinite(value.z) && IsFinite(value.w);
}

JPH::Vec3 ToJolt(const Vec3& value) { return {value.x, value.y, value.z}; }
JPH::Quat ToJolt(const Quat& value) { return {value.x, value.y, value.z, value.w}; }
Vec3 FromJolt(const JPH::Vec3& value) { return {value.GetX(), value.GetY(), value.GetZ()}; }
#ifdef JPH_DOUBLE_PRECISION
Vec3 FromJolt(const JPH::RVec3& value) {
    return {static_cast<float>(value.GetX()), static_cast<float>(value.GetY()),
        static_cast<float>(value.GetZ())};
}
#endif
Quat FromJolt(const JPH::Quat& value) {
    return {value.GetX(), value.GetY(), value.GetZ(), value.GetW()};
}

class Layers final : public JPH::BroadPhaseLayerInterface,
    public JPH::ObjectVsBroadPhaseLayerFilter,
    public JPH::ObjectLayerPairFilter {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return kBroadPhaseLayerCount; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(layer == kDynamicLayer ? kDynamicBroadPhase : kStaticBroadPhase);
    }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return static_cast<JPH::BroadPhaseLayer::Type>(layer) == kDynamicBroadPhase ? "Dynamic" : "Static";
    }
#endif

    bool ShouldCollide(JPH::ObjectLayer first, JPH::BroadPhaseLayer second) const override {
        return first == kDynamicLayer || static_cast<JPH::BroadPhaseLayer::Type>(second) == kDynamicBroadPhase;
    }

    bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override {
        return first == kDynamicLayer || second == kDynamicLayer;
    }
};

bool ValidateConfig(const PhysicsWorldConfig& config, std::string& error) {
    if (!IsFinite(config.Gravity) || config.MaxBodies == 0 || config.MaxBodies > 65536 ||
        config.MaxBodyPairs == 0 || config.MaxBodyPairs > 1048576 ||
        config.MaxContactConstraints == 0 || config.MaxContactConstraints > 1048576) {
        error = "Physics world limits must be finite and within supported ranges";
        return false;
    }
    return true;
}

std::mutex g_joltMutex;
std::size_t g_joltUsers = 0;

void AcquireJolt() {
    const std::lock_guard<std::mutex> lock(g_joltMutex);
    if (g_joltUsers == 0) {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
    ++g_joltUsers;
}

void ReleaseJolt() {
    const std::lock_guard<std::mutex> lock(g_joltMutex);
    if (g_joltUsers == 0) return;
    if (--g_joltUsers == 0) {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
}

class JoltLifetime {
public:
    JoltLifetime() { AcquireJolt(); }
    ~JoltLifetime() { ReleaseJolt(); }
    JoltLifetime(const JoltLifetime&) = delete;
    JoltLifetime& operator=(const JoltLifetime&) = delete;
};

} // namespace

struct PhysicsWorld::Impl {
    explicit Impl(const PhysicsWorldConfig& config) {
        // Jolt requires Jolt.h first and process-wide type registration before
        // constructing any PhysicsSystem. Registration is shared by world instances.
        m_tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(16u * 1024u * 1024u);
        m_jobSystem = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
        m_layers = std::make_unique<Layers>();
        m_system = std::make_unique<JPH::PhysicsSystem>();
        m_system->Init(config.MaxBodies, 0, config.MaxBodyPairs, config.MaxContactConstraints,
            *m_layers, *m_layers, *m_layers);
        m_system->SetGravity(ToJolt(config.Gravity));
        m_slots.resize(config.MaxBodies);
        m_freeIndices.resize(config.MaxBodies);
        for (std::uint32_t index = 0; index < config.MaxBodies; ++index) {
            m_freeIndices[index] = config.MaxBodies - index - 1;
        }
    }

    ~Impl() {
        Clear();
        m_system.reset();
        m_layers.reset();
        m_jobSystem.reset();
        m_tempAllocator.reset();
    }

    struct Slot {
        JPH::BodyID Id{};
        std::uint32_t Generation = 0;
        bool Occupied = false;
    };

    Slot* Find(PhysicsBodyHandle handle) {
        if (!handle.IsValid() || handle.Index >= m_slots.size()) return nullptr;
        Slot& slot = m_slots[handle.Index];
        return slot.Occupied && slot.Generation == handle.Generation ? &slot : nullptr;
    }

    const Slot* Find(PhysicsBodyHandle handle) const {
        if (!handle.IsValid() || handle.Index >= m_slots.size()) return nullptr;
        const Slot& slot = m_slots[handle.Index];
        return slot.Occupied && slot.Generation == handle.Generation ? &slot : nullptr;
    }

    PhysicsBodyHandle AddBody(const PhysicsBodyDesc& desc, std::string& error) {
        error.clear();
        if (m_freeIndices.empty()) {
            error = "Physics body capacity reached";
            return {};
        }
        if (!IsFinite(desc.Position) || !IsFinite(desc.Rotation) ||
            !IsFinite(desc.LinearVelocity) || !IsFinite(desc.AngularVelocity) ||
            !IsFinite(desc.Mass) || !IsFinite(desc.Friction) || !IsFinite(desc.Restitution) ||
            !IsFinite(desc.LinearDamping) || !IsFinite(desc.AngularDamping) ||
            Dot(desc.Rotation, desc.Rotation) <= kEpsilon ||
            (desc.Motion != PhysicsMotion::Static && desc.Motion != PhysicsMotion::Dynamic) ||
            desc.Mass <= 0.0f || desc.Friction < 0.0f || desc.Restitution < 0.0f ||
            desc.LinearDamping < 0.0f ||
            desc.AngularDamping < 0.0f) {
            error = "Physics body transform and material values must be finite and valid";
            return {};
        }

        JPH::RefConst<JPH::Shape> shape;
        if (desc.Shape == PhysicsShape::Box) {
            if (!IsFinite(desc.HalfExtents) || desc.HalfExtents.x <= 0.0f ||
                desc.HalfExtents.y <= 0.0f || desc.HalfExtents.z <= 0.0f) {
                error = "Box half extents must be finite and greater than zero";
                return {};
            }
            JPH::BoxShapeSettings settings(ToJolt(desc.HalfExtents));
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError()) {
                error = "Could not create box shape: " + result.GetError();
                return {};
            }
            shape = result.Get();
        } else if (desc.Shape == PhysicsShape::Sphere) {
            if (!IsFinite(desc.Radius) || desc.Radius <= 0.0f) {
                error = "Sphere radius must be finite and greater than zero";
                return {};
            }
            JPH::SphereShapeSettings settings(desc.Radius);
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError()) {
                error = "Could not create sphere shape: " + result.GetError();
                return {};
            }
            shape = result.Get();
        } else {
            error = "Unsupported physics shape";
            return {};
        }

        const bool dynamic = desc.Motion == PhysicsMotion::Dynamic;
        JPH::BodyCreationSettings settings(shape, ToJolt(desc.Position), ToJolt(Normalize(desc.Rotation)),
            dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
            dynamic ? kDynamicLayer : kStaticLayer);
        if (dynamic) {
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = desc.Mass;
        }
        settings.mLinearVelocity = ToJolt(desc.LinearVelocity);
        settings.mAngularVelocity = ToJolt(desc.AngularVelocity);
        settings.mFriction = desc.Friction;
        settings.mRestitution = desc.Restitution;
        settings.mLinearDamping = desc.LinearDamping;
        settings.mAngularDamping = desc.AngularDamping;
        settings.mAllowSleeping = desc.AllowSleeping;

        JPH::BodyInterface& bodies = m_system->GetBodyInterface();
        JPH::Body* body = bodies.CreateBody(settings);
        if (body == nullptr) {
            error = "Could not allocate physics body";
            return {};
        }
        const JPH::BodyID id = body->GetID();
        bodies.AddBody(id, dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);

        const std::uint32_t index = m_freeIndices.back();
        m_freeIndices.pop_back();
        Slot& slot = m_slots[index];
        slot.Generation = slot.Generation == std::numeric_limits<std::uint32_t>::max()
            ? 1u : slot.Generation + 1;
        slot.Id = id;
        slot.Occupied = true;
        return {index, slot.Generation};
    }

    bool RemoveBody(PhysicsBodyHandle handle) {
        Slot* slot = Find(handle);
        if (slot == nullptr) return false;
        JPH::BodyInterface& bodies = m_system->GetBodyInterface();
        bodies.RemoveBody(slot->Id);
        bodies.DestroyBody(slot->Id);
        slot->Id = JPH::BodyID{};
        slot->Occupied = false;
        m_freeIndices.push_back(handle.Index);
        return true;
    }

    void Clear() {
        if (m_system) {
            JPH::BodyInterface& bodies = m_system->GetBodyInterface();
            for (Slot& slot : m_slots) {
                if (!slot.Occupied) continue;
                bodies.RemoveBody(slot.Id);
                bodies.DestroyBody(slot.Id);
                slot.Id = JPH::BodyID{};
                slot.Occupied = false;
            }
        }
        m_freeIndices.clear();
        m_freeIndices.resize(m_slots.size());
        for (std::uint32_t index = 0; index < m_slots.size(); ++index) {
            m_freeIndices[index] = static_cast<std::uint32_t>(m_slots.size()) - index - 1;
        }
    }

    bool Step(float deltaSeconds, std::string& error) {
        error.clear();
        if (!IsFinite(deltaSeconds) || deltaSeconds < 0.0f || deltaSeconds > kMaximumStep) {
            error = "Physics step must be finite, non-negative and no greater than 1/30 second";
            return false;
        }
        if (deltaSeconds == 0.0f) return true;
        const int collisionSteps = std::max(1, static_cast<int>(std::ceil(deltaSeconds / (1.0f / 60.0f))));
        const JPH::EPhysicsUpdateError updateError = m_system->Update(
            deltaSeconds, collisionSteps, m_tempAllocator.get(), m_jobSystem.get());
        if (updateError != JPH::EPhysicsUpdateError::None) {
            error = "Jolt physics update capacity was exceeded (error mask " +
                std::to_string(static_cast<JPH::uint32>(updateError)) + ")";
            return false;
        }
        return true;
    }

    JoltLifetime m_joltLifetime;
    std::unique_ptr<JPH::TempAllocator> m_tempAllocator;
    std::unique_ptr<JPH::JobSystem> m_jobSystem;
    std::unique_ptr<Layers> m_layers;
    std::unique_ptr<JPH::PhysicsSystem> m_system;
    std::vector<Slot> m_slots;
    std::vector<std::uint32_t> m_freeIndices;
};

PhysicsWorld::PhysicsWorld(const PhysicsWorldConfig& config) {
    std::string error;
    if (!ValidateConfig(config, error)) throw std::invalid_argument(error);
    m_impl = std::make_unique<Impl>(config);
}

PhysicsWorld::~PhysicsWorld() = default;

PhysicsBodyHandle PhysicsWorld::AddBody(const PhysicsBodyDesc& desc, std::string& error) {
    return m_impl->AddBody(desc, error);
}

bool PhysicsWorld::RemoveBody(PhysicsBodyHandle handle) { return m_impl->RemoveBody(handle); }
void PhysicsWorld::Clear() { m_impl->Clear(); }
std::size_t PhysicsWorld::BodyCount() const {
    return m_impl->m_slots.size() - m_impl->m_freeIndices.size();
}
bool PhysicsWorld::Step(float deltaSeconds, std::string& error) { return m_impl->Step(deltaSeconds, error); }

bool PhysicsWorld::GetTransform(PhysicsBodyHandle handle, Vec3& position, Quat& rotation) const {
    const Impl::Slot* slot = m_impl->Find(handle);
    if (slot == nullptr) return false;
    JPH::RVec3 joltPosition;
    JPH::Quat joltRotation;
    m_impl->m_system->GetBodyInterface().GetPositionAndRotation(slot->Id, joltPosition, joltRotation);
    position = FromJolt(joltPosition);
    rotation = FromJolt(joltRotation);
    return true;
}

bool PhysicsWorld::SetTransform(PhysicsBodyHandle handle, const Vec3& position, const Quat& rotation) {
    Impl::Slot* slot = m_impl->Find(handle);
    if (slot == nullptr || !IsFinite(position) || !IsFinite(rotation) ||
        Dot(rotation, rotation) <= kEpsilon) return false;
    m_impl->m_system->GetBodyInterface().SetPositionAndRotation(slot->Id, ToJolt(position),
        ToJolt(Normalize(rotation)), JPH::EActivation::Activate);
    return true;
}

bool PhysicsWorld::GetVelocity(PhysicsBodyHandle handle, Vec3& linear, Vec3& angular) const {
    const Impl::Slot* slot = m_impl->Find(handle);
    if (slot == nullptr) return false;
    linear = FromJolt(m_impl->m_system->GetBodyInterface().GetLinearVelocity(slot->Id));
    angular = FromJolt(m_impl->m_system->GetBodyInterface().GetAngularVelocity(slot->Id));
    return true;
}

void PhysicsWorld::WakeAll() {
    JPH::BodyIDVector ids;
    m_impl->m_system->GetBodies(ids);
    if (!ids.empty()) {
        m_impl->m_system->GetBodyInterface().ActivateBodies(ids.data(), static_cast<int>(ids.size()));
    }
}

} // namespace astra
