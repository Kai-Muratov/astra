#pragma once

#include <cstdint>
#include <vector>

#include "core/Math.h"

namespace astra {

struct ProceduralSphereVertex {
    Vec3 Position{};
    Vec3 Normal{};
    Vec4 Tangent{1.0f, 0.0f, 0.0f, 1.0f};
    Vec2 Uv{};
};

struct ProceduralSphereData {
    std::vector<ProceduralSphereVertex> Vertices;
    std::vector<std::uint32_t> Indices;
};

// Unit UV sphere with duplicated seam/pole vertices for stable texture coords.
// Throws std::invalid_argument for unsupported tessellation densities.
ProceduralSphereData CreateProceduralSphere(std::uint32_t segments = 32,
    std::uint32_t rings = 16);

} // namespace astra
