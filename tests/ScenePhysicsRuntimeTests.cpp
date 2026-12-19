#include "physics/ScenePhysicsRuntime.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "scene/ScenePhysics.h"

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

std::shared_ptr<astra::SceneObject> MakeObject(const std::string& name,
    const astra::Vec3& position) {
    auto model = std::make_shared<astra::Model>();
    model->Nodes.resize(1);
    auto object = std::make_shared<astra::SceneObject>(name, model);
    object->SetPosition(position);
    return object;
}

void EnableSphere(astra::SceneObject& object, astra::PhysicsMotion motion =
    astra::PhysicsMotion::Dynamic) {
    object.Physics.Enabled = true;
    object.Physics.Shape = astra::PhysicsShape::Sphere;
    object.Physics.Motion = motion;
    object.Physics.LinearDamping = 0.0f;
    object.Physics.AngularDamping = 0.0f;
}

void EnableBox(astra::SceneObject& object, const astra::Vec3& halfExtents,
    astra::PhysicsMotion motion = astra::PhysicsMotion::Dynamic) {
    object.Physics.Enabled = true;
    object.Physics.Shape = astra::PhysicsShape::Box;
    object.Physics.Motion = motion;
    object.Physics.HalfExtents = halfExtents;
    object.Physics.LinearDamping = 0.0f;
    object.Physics.AngularDamping = 0.0f;
}

bool Step(astra::ScenePhysicsRuntime& runtime, astra::Scene& scene,
    float delta = 1.0f / 60.0f) {
    scene.BeginStep();
    std::string error;
    const bool result = runtime.Step(scene, delta, error);
    Expect(result, "scene physics step succeeds: " + error);
    return result;
}

void Steps(astra::ScenePhysicsRuntime& runtime, astra::Scene& scene, int count) {
    for (int index = 0; index < count; ++index) Step(runtime, scene);
}
} // namespace

int main() {
    using namespace astra;

    {
        Scene scene;
        auto floor = MakeObject("floor", {0.0f, -0.5f, 0.0f});
        EnableBox(*floor, {10.0f, 0.5f, 10.0f}, PhysicsMotion::Static);
        auto ball = MakeObject("ball", {0.0f, 3.0f, 0.0f});
        EnableSphere(*ball);
        auto renderOnly = MakeObject("render-only", {0.0f, 2.0f, 0.0f});
        renderOnly->Physics.Motion = PhysicsMotion::Dynamic;
        scene.AddObject(floor);
        scene.AddObject(ball);
        scene.AddObject(renderOnly);

        ScenePhysicsRuntime runtime;
        Expect(!runtime.IsPlaying() && runtime.BodyCount() == 0,
            "runtime starts paused without a Jolt world");
        Expect(Step(runtime, scene) && runtime.BodyCount() == 0 &&
            Near(ball->GetPosition().y, 3.0f),
            "Step outside Play neither creates a world nor simulates");

        runtime.SetPlaying(true);
        Expect(Step(runtime, scene, 0.0f) && runtime.BodyCount() == 2,
            "first Play lazily creates only enabled bodies");
        Steps(runtime, scene, 1);
        Expect(ball->GetPosition().y < 3.0f && ball->GetPosition().y > 2.9f,
            "playing runtime applies gravity to the scene object");
        Expect(Near(renderOnly->GetPosition().y, 2.0f) &&
            Near(floor->GetPosition().y, -0.5f),
            "disabled and static objects do not fall");

        runtime.SetPlaying(false);
        const float pausedY = ball->GetPosition().y;
        Steps(runtime, scene, 10);
        Expect(Near(ball->GetPosition().y, pausedY) && runtime.BodyCount() == 2,
            "pause preserves state but prevents all simulation steps");
        runtime.SetPlaying(true);
        Steps(runtime, scene, 180);
        Expect(Near(ball->GetPosition().y, 0.5f, 0.025f),
            "scene dynamic sphere collides with the static scene floor");
    }

    {
        Scene scene;
        auto ball = MakeObject("editable", {0.0f, 10.0f, 0.0f});
        EnableSphere(*ball);
        scene.AddObject(ball);
        ScenePhysicsRuntime runtime;
        runtime.SetPlaying(true);
        Step(runtime, scene, 0.0f);
        Steps(runtime, scene, 30);

        const float beforeMoveY = ball->GetPosition().y;
        ball->SetPosition({4.0f, beforeMoveY, 0.0f});
        Step(runtime, scene);
        Expect(Near(ball->GetPosition().x, 4.0f) &&
            beforeMoveY - ball->GetPosition().y > 0.05f,
            "user transform edit is pushed without resetting accumulated velocity");

        const float beforeScaleY = ball->GetPosition().y;
        ball->SetScale({2.0f, 2.0f, 2.0f});
        Step(runtime, scene);
        Expect(runtime.BodyCount() == 1 && beforeScaleY - ball->GetPosition().y > 0.05f,
            "uniform scale rebuild preserves body count and velocity");

        const Vec3 invalidPosition = ball->GetPosition();
        ball->SetScale({2.0f, 1.0f, 2.0f});
        scene.BeginStep();
        std::string error;
        Expect(!runtime.Step(scene, 1.0f / 60.0f, error) &&
            error.find("uniform") != std::string::npos &&
            Near(ball->GetPosition().y, invalidPosition.y),
            "non-uniform sphere scale reports an error without stepping");
        ball->SetScale({2.0f, 2.0f, 2.0f});
        Expect(Step(runtime, scene), "correcting sphere scale resumes simulation");
    }

    {
        Scene scene;
        auto floor = MakeObject("moving-floor", {0.0f, -0.5f, 0.0f});
        EnableBox(*floor, {10.0f, 0.5f, 10.0f}, PhysicsMotion::Static);
        auto ball = MakeObject("ball", {0.0f, 2.0f, 0.0f});
        EnableSphere(*ball);
        scene.AddObject(floor);
        scene.AddObject(ball);
        ScenePhysicsRuntime runtime;
        runtime.SetPlaying(true);
        Steps(runtime, scene, 150);
        Expect(Near(ball->GetPosition().y, 0.5f, 0.025f),
            "static transform fixture starts at the expected contact height");
        floor->SetPosition({0.0f, -2.0f, 0.0f});
        Steps(runtime, scene, 150);
        Expect(Near(ball->GetPosition().y, -1.0f, 0.03f),
            "user-moved static collider updates subsequent contacts");
    }

    {
        PhysicsWorldConfig config;
        config.Gravity = {};
        Scene scene;
        auto first = MakeObject("first", {0.0f, 1.0f, 0.0f});
        auto second = MakeObject("second", {0.0f, 3.0f, 0.0f});
        EnableSphere(*first);
        EnableSphere(*second);
        scene.AddObject(first);
        scene.AddObject(second);
        ScenePhysicsRuntime runtime(config);
        runtime.SetPlaying(true);
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 2, "structure fixture creates two bodies");

        scene.Objects.erase(scene.Objects.begin());
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 1, "deleting a scene object removes its body");
        scene.AddObject(first);
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 2, "reintroducing an object creates a fresh binding");

        second->Physics.Enabled = false;
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 1, "disabling physics removes the body");
        second->Physics.Enabled = true;
        second->Physics.Friction = 0.9f;
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 2, "re-enabling and property edits rebuild safely");

        runtime.Reset();
        const Vec3 resetPosition = first->GetPosition();
        Expect(!runtime.IsPlaying() && runtime.BodyCount() == 0 &&
            Step(runtime, scene) && runtime.BodyCount() == 0 &&
            Near(first->GetPosition().y, resetPosition.y),
            "Reset releases the world and restores the Play gate");
        runtime.SetPlaying(true);
        Step(runtime, scene, 0.0f);
        Expect(runtime.BodyCount() == 2, "a later Play rebuilds from the current scene");
    }

    {
        Scene scene;
        auto invalid = MakeObject("invalid", {0.0f, 2.0f, 0.0f});
        EnableSphere(*invalid);
        invalid->Physics.Radius = 0.0f;
        scene.AddObject(invalid);
        ScenePhysicsRuntime runtime;
        runtime.SetPlaying(true);
        scene.BeginStep();
        std::string error;
        Expect(!runtime.Step(scene, -1.0f, error) && runtime.BodyCount() == 0,
            "invalid delta is rejected before lazy world creation");
        Expect(!runtime.Step(scene, 1.0f / 60.0f, error) && !error.empty() &&
            runtime.BodyCount() == 0 && Near(invalid->GetPosition().y, 2.0f),
            "invalid enabled properties fail before simulation");
        invalid->Physics.Radius = 0.5f;
        Expect(Step(runtime, scene, 0.0f) && runtime.BodyCount() == 1,
            "fixing properties allows the next step to succeed");
    }

    {
        PhysicsWorldConfig config;
        config.MaxBodies = 1;
        Scene scene;
        auto first = MakeObject("first", {0.0f, 1.0f, 0.0f});
        auto second = MakeObject("second", {0.0f, 2.0f, 0.0f});
        EnableBox(*first, {0.5f, 0.5f, 0.5f});
        EnableBox(*second, {0.5f, 0.5f, 0.5f});
        first->SetScale({-2.0f, 1.0f, 3.0f});
        scene.AddObject(first);
        scene.AddObject(second);
        ScenePhysicsRuntime runtime(config);
        runtime.SetPlaying(true);
        scene.BeginStep();
        std::string error;
        Expect(!runtime.Step(scene, 0.0f, error) &&
            error.find("second") != std::string::npos &&
            error.find("capacity") != std::string::npos && runtime.BodyCount() == 1,
            "negative/component-wise box scale succeeds before the second body hits capacity");
        scene.Objects.erase(scene.Objects.begin() + 1);
        Expect(Step(runtime, scene, 0.0f) && runtime.BodyCount() == 1,
            "removing excess objects allows simulation to resume");
    }

    if (failures != 0) {
        std::cerr << failures << " scene physics runtime test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All scene physics runtime tests passed\n";
    return EXIT_SUCCESS;
}
