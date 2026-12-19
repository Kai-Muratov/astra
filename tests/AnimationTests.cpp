#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "scene/Animation.h"
#include "scene/Scene.h"
#include "scene/Skinning.h"

namespace {
int failures = 0;
void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
bool Near(float a, float b) { return std::fabs(a - b) < 1.0e-4f; }
void ExpectVector(const std::vector<float>& values, const std::vector<float>& expected,
    const std::string& message) {
    Expect(values.size() == expected.size(), message + " (size)");
    if (values.size() != expected.size()) return;
    for (std::size_t index = 0; index < values.size(); ++index) {
        Expect(Near(values[index], expected[index]), message + " (component " + std::to_string(index) + ")");
    }
}
}

int main() {
    using namespace astra;

    AnimationChannel translation;
    translation.Path = AnimationPath::Translation;
    translation.Times = {0.0f, 2.0f};
    translation.Values = {0, 0, 0, 2, 4, 6};
    ExpectVector(SampleAnimationChannel(translation, 1.0f), {1, 2, 3}, "linear translation");
    ExpectVector(SampleAnimationChannel(translation, -1.0f), {0, 0, 0}, "first key clamp");
    ExpectVector(SampleAnimationChannel(translation, 3.0f), {2, 4, 6}, "last key clamp");

    AnimationChannel step = translation;
    step.Interpolation = AnimationInterpolation::Step;
    step.Times = {0.0f, 1.0f, 2.0f};
    step.Values = {0, 0, 0, 1, 1, 1, 2, 2, 2};
    ExpectVector(SampleAnimationChannel(step, 0.99f), {0, 0, 0}, "step holds current key");
    ExpectVector(SampleAnimationChannel(step, 1.0f), {1, 1, 1}, "step changes at key time");

    AnimationChannel rotation;
    rotation.Path = AnimationPath::Rotation;
    rotation.Times = {0.0f, 1.0f};
    rotation.Values = {0, 0, 0, 1, 0, 0, 1, 0};
    const std::vector<float> halfway = SampleAnimationChannel(rotation, 0.5f);
    ExpectVector(halfway, {0, 0, std::sqrt(0.5f), std::sqrt(0.5f)}, "quaternion slerp");

    AnimationChannel cubic;
    cubic.Path = AnimationPath::Translation;
    cubic.Interpolation = AnimationInterpolation::CubicSpline;
    cubic.Times = {0.0f, 1.0f};
    cubic.Values = {
        0, 0, 0,  0, 0, 0,  2, 2, 2,
        0, 0, 0,  2, 2, 2,  0, 0, 0
    };
    ExpectVector(SampleAnimationChannel(cubic, 0.5f), {1.25f, 1.25f, 1.25f},
        "cubic Hermite uses value and tangent slots");

    AnimationChannel empty;
    ExpectVector(SampleAnimationChannel(empty, 0.0f), {0, 0, 0}, "empty channel is safe");

    Expect(Near(WrapAnimationTime(2.0f, 2.0f), 0.0f), "playback wraps at the exact endpoint");
    Expect(Near(WrapAnimationTime(-0.25f, 2.0f), 1.75f), "playback wraps negative time");
    Expect(Near(ClampAnimationTime(2.0f, 2.0f), 2.0f), "scrubbing retains the exact endpoint");
    Expect(Near(ClampAnimationTime(3.0f, 2.0f), 2.0f), "scrubbing clamps past the endpoint");
    Expect(Near(ClampAnimationTime(-1.0f, 2.0f), 0.0f), "scrubbing clamps before the start");
    Expect(Near(ClampAnimationTime(1.0f, 0.0f), 0.0f), "empty clips scrub to zero");
    Expect(Near(ClampAnimationTime(std::numeric_limits<float>::quiet_NaN(), 2.0f), 0.0f),
        "non-finite scrub time is safe");

    Expect(SkinPaletteSize(0) == 0, "empty skin palette");
    Expect(SkinPaletteSize(kMaxSkinJoints) == 64, "full skin palette");
    Expect(SkinPaletteSize(kMaxSkinJoints + 1) == kMaxSkinJoints,
        "palette upload count is clamped to the HLSL array");
    Expect(!HasSkinningAttributes(false, false) && !HasSkinningAttributes(true, false) &&
        !HasSkinningAttributes(false, true) && HasSkinningAttributes(true, true),
        "only primitives with both JOINTS and WEIGHTS are skinned");
    const Mat4 root = Translation({10.0f, 0.0f, 0.0f});
    const Mat4 node = Translation({0.0f, 2.0f, 0.0f});
    const Mat4 mixedUnskinned = ResolvePrimitiveWorld(root, node, false);
    const Mat4 mixedSkinned = ResolvePrimitiveWorld(root, node, true);
    Expect(Near(mixedUnskinned.At(0, 3), 10.0f) && Near(mixedUnskinned.At(1, 3), 2.0f) &&
        Near(mixedSkinned.At(0, 3), 10.0f) && Near(mixedSkinned.At(1, 3), 0.0f),
        "mixed mesh keeps node world only for its unskinned primitive");

    auto model = std::make_shared<Model>();
    model->Nodes.resize(1);
    model->Nodes[0].Name = "Root";
    AnimationClip clip;
    clip.Name = "Move";
    clip.Duration = 2.0f;
    clip.Channels.push_back(translation);
    clip.Channels.back().NodeIndex = 0;
    model->Animations.push_back(clip);
    SceneObject object("animated", model);
    Expect(object.PlayAnimationAt(0), "scene object selects an animation by index");
    object.SetAnimationTime(clip.Duration);
    Expect(Near(object.AnimationTime(), clip.Duration),
        "SceneObject scrubbing retains the exact clip endpoint");
    const Mat4 endpoint = object.NodeWorld(0, 1.0f);
    Expect(Near(endpoint.At(0, 3), 2.0f) && Near(endpoint.At(1, 3), 4.0f) &&
        Near(endpoint.At(2, 3), 6.0f), "SceneObject evaluates the endpoint pose");
    object.Update(0.0f);
    Expect(Near(object.AnimationTime(), 0.0f),
        "playback wraps an endpoint on the next update");
    object.SetAnimationTime(99.0f);
    Expect(Near(object.AnimationTime(), clip.Duration),
        "SceneObject scrubbing clamps beyond the endpoint");

    if (failures == 0) std::cout << "All animation tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
