#include "physics/PhysicsWorld.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
int failures = 0;

void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float epsilon = 1.0e-4f) {
    return std::fabs(a - b) <= epsilon;
}

astra::PhysicsBodyDesc Sphere(const astra::Vec3& position, float radius = 0.5f) {
    astra::PhysicsBodyDesc desc;
    desc.Shape = astra::PhysicsShape::Sphere;
    desc.Radius = radius;
    desc.Position = position;
    desc.Friction = 0.4f;
    desc.LinearDamping = 0.0f;
    desc.AngularDamping = 0.0f;
    return desc;
}

astra::PhysicsBodyDesc Box(const astra::Vec3& position, const astra::Vec3& halfExtents) {
    astra::PhysicsBodyDesc desc;
    desc.Position = position;
    desc.HalfExtents = halfExtents;
    desc.LinearDamping = 0.0f;
    desc.AngularDamping = 0.0f;
    return desc;
}

astra::PhysicsBodyHandle Add(astra::PhysicsWorld& world, const astra::PhysicsBodyDesc& desc) {
    std::string error;
    const astra::PhysicsBodyHandle handle = world.AddBody(desc, error);
    Expect(handle.IsValid(), "body creation succeeds: " + error);
    return handle;
}

void Step(astra::PhysicsWorld& world, int count, float delta = 1.0f / 60.0f) {
    for (int index = 0; index < count; ++index) {
        std::string error;
        Expect(world.Step(delta, error), "physics step succeeds: " + error);
    }
}

astra::Vec3 Position(const astra::PhysicsWorld& world, astra::PhysicsBodyHandle handle) {
    astra::Vec3 position{999.0f, 999.0f, 999.0f};
    astra::Quat rotation;
    Expect(world.GetTransform(handle, position, rotation), "transform read succeeds");
    return position;
}
} // namespace

int main() {
    using namespace astra;

    bool rejected = false;
    try {
        PhysicsWorldConfig config;
        config.MaxBodies = 0;
        PhysicsWorld invalid(config);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    Expect(rejected, "invalid world capacity is rejected");

    {
        PhysicsWorld world;
        Expect(world.BodyCount() == 0, "new world is empty");
        std::string error;
        Expect(world.Step(0.0f, error), "zero step is accepted");
        Expect(!world.Step(-0.1f, error) && !error.empty(), "negative step is rejected");
        Expect(!world.Step(0.1f, error) && !error.empty(), "unbounded step is rejected");
        Expect(!world.Step(std::numeric_limits<float>::quiet_NaN(), error),
            "non-finite step is rejected");

        PhysicsBodyDesc desc = Sphere({0.0f, 5.0f, 0.0f});
        const PhysicsBodyHandle ball = Add(world, desc);
        const Vec3 initial = Position(world, ball);
        Expect(world.Step(0.0f, error) && Near(Position(world, ball).y, initial.y),
            "zero step does not simulate");
        Step(world, 1);
        const Vec3 falling = Position(world, ball);
        Expect(falling.y < initial.y && falling.y > 4.9f, "gravity advances a dynamic sphere");

        PhysicsBodyDesc floor = Box({0.0f, -0.5f, 0.0f}, {10.0f, 0.5f, 10.0f});
        floor.Motion = PhysicsMotion::Static;
        const PhysicsBodyHandle ground = Add(world, floor);
        Step(world, 180);
        const Vec3 resting = Position(world, ball);
        Expect(Near(resting.y, 0.5f, 0.025f), "dynamic sphere collides with static box floor");
        Expect(Near(Position(world, ground).y, -0.5f), "static floor does not fall");
        Vec3 linear{};
        Vec3 angular{};
        Expect(world.GetVelocity(ball, linear, angular) && Length(linear) < 0.15f,
            "resting sphere loses vertical velocity");

        Vec3 ignoredPosition{};
        Quat ignoredRotation{};
        Expect(!world.GetTransform({}, ignoredPosition, ignoredRotation),
            "invalid handle cannot be read");
    }

    {
        PhysicsWorldConfig config;
        config.Gravity = {};
        PhysicsWorld world(config);
        PhysicsBodyDesc left = Sphere({-2.0f, 0.0f, 0.0f});
        left.LinearVelocity = {2.0f, 0.0f, 0.0f};
        left.Restitution = 1.0f;
        left.Friction = 0.0f;
        PhysicsBodyDesc right = Sphere({2.0f, 0.0f, 0.0f});
        right.LinearVelocity = {-2.0f, 0.0f, 0.0f};
        right.Restitution = 1.0f;
        right.Friction = 0.0f;
        const PhysicsBodyHandle a = Add(world, left);
        const PhysicsBodyHandle b = Add(world, right);
        Step(world, 120);
        Vec3 velocityA{};
        Vec3 velocityB{};
        Vec3 ignoredAngular{};
        Expect(world.GetVelocity(a, velocityA, ignoredAngular) &&
            world.GetVelocity(b, velocityB, ignoredAngular), "dynamic velocities can be read");
        Expect(velocityA.x < -0.5f && velocityB.x > 0.5f,
            "dynamic bodies collide with each other and exchange momentum");
        Expect(Position(world, a).x < Position(world, b).x,
            "colliding dynamic bodies remain ordered");
    }

    {
        PhysicsWorldConfig config;
        config.MaxBodies = 1;
        PhysicsWorld world(config);
        const PhysicsBodyHandle first = Add(world, Sphere({0.0f, 2.0f, 0.0f}));
        std::string error;
        Expect(!world.AddBody(Sphere({1.0f, 2.0f, 0.0f}), error).IsValid() && !error.empty(),
            "body capacity is enforced");
        Expect(world.RemoveBody(first), "existing body can be removed");
        Expect(!world.RemoveBody(first), "removing a body twice is rejected");
        Expect(world.BodyCount() == 0, "remove updates body count");

        const PhysicsBodyHandle replacement = Add(world, Sphere({1.0f, 3.0f, 0.0f}));
        Expect(replacement.IsValid() && replacement != first,
            "reused slot receives a new generation");
        Vec3 position{};
        Quat rotation{};
        Expect(!world.GetTransform(first, position, rotation),
            "stale handle cannot access replacement body");
        Expect(world.SetTransform(replacement, {2.0f, 4.0f, 0.0f},
            FromAxisAngle({0.0f, 1.0f, 0.0f}, kPi)), "transform can be set");
        Expect(world.GetTransform(replacement, position, rotation) &&
            Near(position.x, 2.0f) && Near(position.y, 4.0f) && Near(std::fabs(rotation.y), 1.0f),
            "transform round-trip preserves position and rotation");
        Expect(!world.SetTransform(replacement, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}),
            "zero quaternion is rejected");
        world.Clear();
        Expect(world.BodyCount() == 0 && !world.GetTransform(replacement, position, rotation),
            "clear destroys all bodies and invalidates handles");
    }

    {
        PhysicsBodyDesc desc = Sphere({0.0f, 1.0f, 0.0f});
        desc.Radius = 0.0f;
        PhysicsWorld world;
        std::string error;
        Expect(!world.AddBody(desc, error).IsValid(), "zero sphere radius is rejected");
        desc = Box({0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 1.0f});
        Expect(!world.AddBody(desc, error).IsValid(), "zero box extent is rejected");
        desc = Sphere({0.0f, 1.0f, 0.0f});
        desc.Mass = std::numeric_limits<float>::infinity();
        Expect(!world.AddBody(desc, error).IsValid(), "non-finite mass is rejected");
    }

    {
        PhysicsWorld first;
        PhysicsWorld second;
        const PhysicsBodyHandle a = Add(first, Sphere({0.0f, 2.0f, 0.0f}));
        const PhysicsBodyHandle b = Add(second, Sphere({0.0f, 3.0f, 0.0f}));
        Step(first, 2);
        Expect(Position(first, a).y < 2.0f && Near(Position(second, b).y, 3.0f),
            "simultaneous worlds have independent simulation state");
    }

    if (failures != 0) {
        std::cerr << failures << " physics world test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "PhysicsWorld tests passed\n";
    return EXIT_SUCCESS;
}
