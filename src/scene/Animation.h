#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/Math.h"

namespace astra {

enum class AnimationPath : std::uint32_t { Translation, Rotation, Scale };
enum class AnimationInterpolation : std::uint32_t { Linear, Step, CubicSpline };

struct AnimationChannel {
    int NodeIndex = -1;
    AnimationPath Path = AnimationPath::Translation;
    AnimationInterpolation Interpolation = AnimationInterpolation::Linear;
    std::vector<float> Times;
    // Linear/step: key * components. Cubic: key * 3 * components
    // (in-tangent, value, out-tangent), as specified by glTF.
    std::vector<float> Values;

    std::size_t ComponentCount() const {
        return Path == AnimationPath::Rotation ? 4u : 3u;
    }
};

struct AnimationClip {
    std::string Name;
    float Duration = 0.0f;
    std::vector<AnimationChannel> Channels;
};

// Playback loops, while explicit scrubbing clamps to the clip endpoints.
// Non-finite input and clips without a positive finite duration evaluate at 0.
float WrapAnimationTime(float time, float duration);
float ClampAnimationTime(float time, float duration);

// Samples one channel. Rotation output is normalized and linear rotation keys
// use spherical interpolation; cubic rotation uses normalized Hermite output.
std::vector<float> SampleAnimationChannel(const AnimationChannel& channel, float time);

} // namespace astra
