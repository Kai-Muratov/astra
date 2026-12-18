#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "scene/Animation.h"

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

    if (failures == 0) std::cout << "All animation tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
