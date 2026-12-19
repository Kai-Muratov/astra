#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/Math.h"
#include "scene/Model.h"
#include "scene/ScenePhysics.h"

namespace astra {

class SceneObject {
public:
    SceneObject(std::string name, std::shared_ptr<Model> model);

    void BeginStep();
    void Update(float deltaTime);

    void SetPosition(const Vec3& position) { m_position = position; }
    const Vec3& GetPosition() const { return m_position; }
    void SetScale(const Vec3& scale) { m_scale = scale; }
    void SetRotation(const Quat& rotation) { m_rotation = Normalize(rotation); }
    const Quat& GetRotation() const { return m_rotation; }
    void Rotate(const Vec3& axis, float degrees);
    void SetTint(const Vec4& tint) { m_tint = tint; }
    const Vec3& GetScale() const { return m_scale; }

    bool PlayAnimation(const std::string& name);
    bool PlayAnimationAt(int index);
    bool HasAnimation(const std::string& name) const;
    void StopAnimation();

    Mat4 RootTransform(float alpha) const;
    Mat4 NodeWorld(int nodeIndex, float alpha) const;
    Mat4 SkinMatrix(int skinIndex, int jointIndex, float alpha) const;
    int SkinJointCount(int skinIndex) const;

    const std::string& Name() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }
    const std::shared_ptr<Model>& GetModel() const { return m_model; }
    const Vec4& Tint() const { return m_tint; }

    int ActiveAnimation() const { return m_activeAnimation; }
    float AnimationTime() const { return m_animationTime; }
    void SetAnimationTime(float time);

    // Empty SourcePath plus PrimitiveKind identifies a procedural cube/plane.
    std::filesystem::path SourcePath;
    std::string PrimitiveKind;
    bool Visible = true;
    bool CastsShadow = true;
    ScenePhysicsData Physics;

private:
    struct Pose {
        Vec3 Translation{};
        Quat Rotation = Quat::Identity();
        Vec3 Scale{1.0f, 1.0f, 1.0f};
    };

    void Rebuild();

    std::string m_name;
    std::shared_ptr<Model> m_model;
    std::vector<Pose> m_poses;
    std::vector<Mat4> m_nodeWorlds;
    std::vector<Mat4> m_previousNodeWorlds;
    std::vector<std::vector<Mat4>> m_skinMatrices;
    std::vector<std::vector<Mat4>> m_previousSkinMatrices;

    Vec3 m_position{};
    Vec3 m_previousPosition{};
    Quat m_rotation = Quat::Identity();
    Quat m_previousRotation = Quat::Identity();
    Vec3 m_scale{1.0f, 1.0f, 1.0f};
    Vec3 m_previousScale{1.0f, 1.0f, 1.0f};
    Vec4 m_tint{1.0f, 1.0f, 1.0f, 1.0f};

    int m_activeAnimation = -1;
    float m_animationTime = 0.0f;
};

struct DirectionalLight {
    // Direction in which light travels. The shader uses -Direction as L.
    Vec3 Direction = Normalize({-0.45f, -1.0f, -0.35f});
    Vec3 Color{1.0f, 0.95f, 0.88f};
    float Intensity = 3.0f;
    Vec3 Target{};
    float ShadowExtent = 11.0f;
    float ShadowNear = 0.5f;
    float ShadowFar = 45.0f;
    bool CastsShadow = true;
};

struct PointLight {
    Vec3 Position{};
    Vec3 Color{1.0f, 1.0f, 1.0f};
    float Intensity = 8.0f;
    float Range = 6.0f;
};

struct Scene {
    std::vector<std::shared_ptr<SceneObject>> Objects;
    DirectionalLight Sun;
    std::vector<PointLight> PointLights;
    Vec3 SkyColor{0.32f, 0.45f, 0.68f};
    Vec3 GroundColor{0.12f, 0.10f, 0.08f};
    float AmbientIntensity = 0.45f;
    Vec3 ClearColor{0.025f, 0.035f, 0.055f};
    bool SkyboxEnabled = true;
    std::filesystem::path SkyboxPath;
    float SkyboxIntensity = 1.0f;
    float SkyboxRotationDegrees = 0.0f;
    std::string ScriptPath = "scripts/demo.lua";

    void AddObject(const std::shared_ptr<SceneObject>& object) { Objects.push_back(object); }
    void BeginStep();
    void Update(float deltaTime);
};

} // namespace astra
