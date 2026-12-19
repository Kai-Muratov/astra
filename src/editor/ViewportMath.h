#pragma once

#include <algorithm>
#include <cmath>

#include "core/Math.h"

namespace astra {

inline Vec2 FitSizeToBox(float width, float height, float maxWidth, float maxHeight) {
    const float safeWidth = std::max(1.0f, width);
    const float safeHeight = std::max(1.0f, height);
    const float scale = std::min(std::max(1.0f, maxWidth) / safeWidth,
        std::max(1.0f, maxHeight) / safeHeight);
    return {std::max(1.0f, safeWidth * scale), std::max(1.0f, safeHeight * scale)};
}

// Clips a world-space segment against the camera near plane. Grid lines often
// cross the camera when the user zooms in; dropping the whole line makes most
// of the grid disappear. The returned endpoints remain in world space so the
// regular view-projection can be used for screen projection afterwards.
inline bool ClipLineToNearPlane(const Mat4& view, float nearPlane,
    Vec3& start, Vec3& end) {
    const float nearZ = -std::max(nearPlane, kEpsilon);
    const Vec4 viewStart = view.Transform({start, 1.0f});
    const Vec4 viewEnd = view.Transform({end, 1.0f});
    const bool startInside = viewStart.z <= nearZ;
    const bool endInside = viewEnd.z <= nearZ;
    if (!startInside && !endInside) return false;
    if (startInside && endInside) return true;

    const bool clipStart = !startInside;
    const Vec4& outside = clipStart ? viewStart : viewEnd;
    const Vec4& inside = clipStart ? viewEnd : viewStart;
    const Vec3& outsideWorld = clipStart ? start : end;
    const Vec3& insideWorld = clipStart ? end : start;
    const float denominator = inside.z - outside.z;
    if (std::fabs(denominator) <= kEpsilon) return false;
    const float t = Saturate((nearZ - outside.z) / denominator);
    const Vec3 clipped = Lerp(outsideWorld, insideWorld, t);
    if (clipStart) start = clipped;
    else end = clipped;
    return true;
}

} // namespace astra
