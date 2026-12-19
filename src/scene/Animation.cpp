#include "scene/Animation.h"

#include <algorithm>
#include <cmath>

namespace astra {

float WrapAnimationTime(float time, float duration) {
    if (!std::isfinite(time) || !std::isfinite(duration) || duration <= kEpsilon) {
        return 0.0f;
    }
    float wrapped = std::fmod(time, duration);
    if (wrapped < 0.0f) wrapped += duration;
    return wrapped;
}

float ClampAnimationTime(float time, float duration) {
    if (!std::isfinite(time) || !std::isfinite(duration) || duration <= kEpsilon) {
        return 0.0f;
    }
    return std::clamp(time, 0.0f, duration);
}

std::vector<float> SampleAnimationChannel(const AnimationChannel& channel, float time) {
    const std::size_t components = channel.ComponentCount();
    std::vector<float> result(components, 0.0f);
    const std::size_t keyCount = channel.Times.size();
    if (keyCount == 0 || channel.Values.size() < keyCount * components) {
        return result;
    }

    const bool cubic = channel.Interpolation == AnimationInterpolation::CubicSpline;
    const std::size_t stride = components * (cubic ? 3u : 1u);
    if (channel.Values.size() < keyCount * stride) {
        return result;
    }
    const auto valueOffset = [components, stride, cubic](std::size_t key) {
        return key * stride + (cubic ? components : 0u);
    };

    if (keyCount == 1 || time <= channel.Times.front()) {
        const std::size_t offset = valueOffset(0);
        std::copy_n(channel.Values.data() + offset, components, result.data());
    } else if (time >= channel.Times.back()) {
        const std::size_t offset = valueOffset(keyCount - 1);
        std::copy_n(channel.Values.data() + offset, components, result.data());
    } else {
        const auto upper = std::upper_bound(channel.Times.begin(), channel.Times.end(), time);
        const std::size_t next = static_cast<std::size_t>(upper - channel.Times.begin());
        const std::size_t current = next - 1;
        const float duration = std::max(channel.Times[next] - channel.Times[current], kEpsilon);
        const float t = Saturate((time - channel.Times[current]) / duration);

        if (channel.Interpolation == AnimationInterpolation::Step) {
            const std::size_t offset = valueOffset(current);
            std::copy_n(channel.Values.data() + offset, components, result.data());
        } else if (!cubic && channel.Path == AnimationPath::Rotation) {
            const std::size_t aOffset = valueOffset(current);
            const std::size_t bOffset = valueOffset(next);
            const Quat a{channel.Values[aOffset], channel.Values[aOffset + 1],
                channel.Values[aOffset + 2], channel.Values[aOffset + 3]};
            const Quat b{channel.Values[bOffset], channel.Values[bOffset + 1],
                channel.Values[bOffset + 2], channel.Values[bOffset + 3]};
            const Quat value = Slerp(a, b, t);
            result = {value.x, value.y, value.z, value.w};
        } else if (!cubic) {
            const std::size_t aOffset = valueOffset(current);
            const std::size_t bOffset = valueOffset(next);
            for (std::size_t component = 0; component < components; ++component) {
                result[component] = Lerp(channel.Values[aOffset + component],
                    channel.Values[bOffset + component], t);
            }
        } else {
            const float t2 = t * t;
            const float t3 = t2 * t;
            const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
            const float h10 = t3 - 2.0f * t2 + t;
            const float h01 = -2.0f * t3 + 3.0f * t2;
            const float h11 = t3 - t2;
            for (std::size_t component = 0; component < components; ++component) {
                const float value0 = channel.Values[valueOffset(current) + component];
                const float value1 = channel.Values[valueOffset(next) + component];
                const float outTangent = channel.Values[current * stride + 2 * components + component];
                const float inTangent = channel.Values[next * stride + component];
                result[component] = h00 * value0 + h10 * duration * outTangent +
                    h01 * value1 + h11 * duration * inTangent;
            }
        }
    }

    if (channel.Path == AnimationPath::Rotation) {
        const Quat rotation = Normalize({result[0], result[1], result[2], result[3]});
        result = {rotation.x, rotation.y, rotation.z, rotation.w};
    }
    return result;
}

} // namespace astra
