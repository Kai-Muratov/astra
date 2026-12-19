#include "scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <utility>

namespace astra {

SceneObject::SceneObject(std::string name, std::shared_ptr<Model> model)
    : m_name(std::move(name)), m_model(std::move(model)) {
    if (!m_model) {
        throw std::invalid_argument("SceneObject requires a model");
    }
    m_poses.resize(m_model->Nodes.size());
    for (std::size_t index = 0; index < m_model->Nodes.size(); ++index) {
        const ModelNode& node = m_model->Nodes[index];
        m_poses[index] = {node.Translation, node.Rotation, node.Scale};
    }
    m_nodeWorlds.resize(m_model->Nodes.size());
    m_previousNodeWorlds.resize(m_model->Nodes.size());
    m_skinMatrices.resize(m_model->Skins.size());
    m_previousSkinMatrices.resize(m_model->Skins.size());
    for (std::size_t skin = 0; skin < m_model->Skins.size(); ++skin) {
        m_skinMatrices[skin].resize(m_model->Skins[skin].Joints.size());
        m_previousSkinMatrices[skin].resize(m_model->Skins[skin].Joints.size());
    }
    Rebuild();
    m_previousNodeWorlds = m_nodeWorlds;
    m_previousSkinMatrices = m_skinMatrices;
}

void SceneObject::BeginStep() {
    m_previousPosition = m_position;
    m_previousRotation = m_rotation;
    m_previousScale = m_scale;
    m_previousNodeWorlds = m_nodeWorlds;
    m_previousSkinMatrices = m_skinMatrices;
}

void SceneObject::Update(float deltaTime) {
    if (m_activeAnimation < 0 || m_activeAnimation >= static_cast<int>(m_model->Animations.size())) {
        return;
    }
    const AnimationClip& clip = m_model->Animations[m_activeAnimation];
    m_animationTime = WrapAnimationTime(m_animationTime + deltaTime, clip.Duration);
    Rebuild();
}

void SceneObject::Rotate(const Vec3& axis, float degrees) {
    const Quat delta = FromAxisAngle(axis, Radians(degrees));
    m_rotation = Normalize(delta * m_rotation);
}

bool SceneObject::PlayAnimation(const std::string& name) {
    return PlayAnimationAt(m_model->FindAnimation(name));
}

bool SceneObject::PlayAnimationAt(int index) {
    if (index < 0 || index >= static_cast<int>(m_model->Animations.size())) {
        return false;
    }
    m_activeAnimation = index;
    m_animationTime = 0.0f;
    Rebuild();
    return true;
}

bool SceneObject::HasAnimation(const std::string& name) const {
    return m_model->FindAnimation(name) >= 0;
}

void SceneObject::StopAnimation() {
    m_activeAnimation = -1;
    m_animationTime = 0.0f;
    Rebuild();
}

void SceneObject::SetAnimationTime(float time) {
    if (m_activeAnimation < 0 || m_activeAnimation >= static_cast<int>(m_model->Animations.size())) {
        return;
    }
    const float duration = m_model->Animations[m_activeAnimation].Duration;
    m_animationTime = ClampAnimationTime(time, duration);
    Rebuild();
}

Mat4 SceneObject::RootTransform(float alpha) const {
    const float t = Saturate(alpha);
    return TransformTRS(Lerp(m_previousPosition, m_position, t),
        Slerp(m_previousRotation, m_rotation, t), Lerp(m_previousScale, m_scale, t));
}

Mat4 SceneObject::NodeWorld(int nodeIndex, float alpha) const {
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodeWorlds.size())) {
        return Mat4::Identity();
    }
    return Lerp(m_previousNodeWorlds[nodeIndex], m_nodeWorlds[nodeIndex], Saturate(alpha));
}

Mat4 SceneObject::SkinMatrix(int skinIndex, int jointIndex, float alpha) const {
    if (skinIndex < 0 || skinIndex >= static_cast<int>(m_skinMatrices.size()) ||
        jointIndex < 0 || jointIndex >= static_cast<int>(m_skinMatrices[skinIndex].size())) {
        return Mat4::Identity();
    }
    return Lerp(m_previousSkinMatrices[skinIndex][jointIndex],
        m_skinMatrices[skinIndex][jointIndex], Saturate(alpha));
}

int SceneObject::SkinJointCount(int skinIndex) const {
    if (skinIndex < 0 || skinIndex >= static_cast<int>(m_model->Skins.size())) {
        return 0;
    }
    return static_cast<int>(m_model->Skins[skinIndex].Joints.size());
}

void SceneObject::Rebuild() {
    for (std::size_t index = 0; index < m_model->Nodes.size(); ++index) {
        const ModelNode& node = m_model->Nodes[index];
        m_poses[index] = {node.Translation, node.Rotation, node.Scale};
    }

    if (m_activeAnimation >= 0 && m_activeAnimation < static_cast<int>(m_model->Animations.size())) {
        const AnimationClip& clip = m_model->Animations[m_activeAnimation];
        for (const AnimationChannel& channel : clip.Channels) {
            if (channel.NodeIndex < 0 || channel.NodeIndex >= static_cast<int>(m_poses.size())) {
                continue;
            }
            const std::vector<float> values = SampleAnimationChannel(channel, m_animationTime);
            Pose& pose = m_poses[channel.NodeIndex];
            if (channel.Path == AnimationPath::Translation) {
                pose.Translation = {values[0], values[1], values[2]};
            } else if (channel.Path == AnimationPath::Rotation) {
                pose.Rotation = {values[0], values[1], values[2], values[3]};
            } else {
                pose.Scale = {values[0], values[1], values[2]};
            }
        }
    }

    std::vector<std::uint8_t> visitState(m_model->Nodes.size(), 0);
    std::function<void(int, const Mat4&)> visit = [&](int nodeIndex, const Mat4& parentWorld) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_model->Nodes.size()) || visitState[nodeIndex] != 0) {
            return;
        }
        visitState[nodeIndex] = 1;
        const Pose& pose = m_poses[nodeIndex];
        m_nodeWorlds[nodeIndex] = parentWorld * TransformTRS(pose.Translation, pose.Rotation, pose.Scale);
        for (int child : m_model->Nodes[nodeIndex].Children) {
            visit(child, m_nodeWorlds[nodeIndex]);
        }
        visitState[nodeIndex] = 2;
    };

    for (std::size_t index = 0; index < m_model->Nodes.size(); ++index) {
        const int parent = m_model->Nodes[index].Parent;
        if (parent < 0 || parent >= static_cast<int>(m_model->Nodes.size())) {
            visit(static_cast<int>(index), Mat4::Identity());
        }
    }
    // Also covers malformed/disconnected hierarchies without recursing forever.
    for (std::size_t index = 0; index < m_model->Nodes.size(); ++index) {
        if (visitState[index] == 0) {
            visit(static_cast<int>(index), Mat4::Identity());
        }
    }

    for (std::size_t skinIndex = 0; skinIndex < m_model->Skins.size(); ++skinIndex) {
        const ModelSkin& skin = m_model->Skins[skinIndex];
        for (std::size_t joint = 0; joint < skin.Joints.size(); ++joint) {
            const int nodeIndex = skin.Joints[joint];
            const Mat4 global = nodeIndex >= 0 && nodeIndex < static_cast<int>(m_nodeWorlds.size())
                ? m_nodeWorlds[nodeIndex]
                : Mat4::Identity();
            const Mat4 inverseBind = joint < skin.InverseBindMatrices.size()
                ? skin.InverseBindMatrices[joint]
                : Mat4::Identity();
            m_skinMatrices[skinIndex][joint] = global * inverseBind;
        }
    }
}

void Scene::BeginStep() {
    for (auto& object : Objects) {
        if (object) object->BeginStep();
    }
}

void Scene::Update(float deltaTime) {
    for (auto& object : Objects) {
        if (object) object->Update(deltaTime);
    }
}

} // namespace astra
