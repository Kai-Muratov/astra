#include "scene/ProceduralSphere.h"

#include <cmath>
#include <stdexcept>

namespace astra {

ProceduralSphereData CreateProceduralSphere(std::uint32_t segments, std::uint32_t rings) {
    if (segments < 3 || segments > 256 || rings < 2 || rings > 128) {
        throw std::invalid_argument("UV sphere requires 3..256 segments and 2..128 rings");
    }

    ProceduralSphereData data;
    const std::size_t rowSize = static_cast<std::size_t>(segments) + 1u;
    data.Vertices.reserve(static_cast<std::size_t>(rings + 1u) * rowSize);
    data.Indices.reserve(static_cast<std::size_t>(segments) * rings * 6u);
    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float phi = v * kPi;
        const float sinPhi = std::sin(phi);
        const float cosPhi = std::cos(phi);
        for (std::uint32_t segment = 0; segment <= segments; ++segment) {
            const float u = static_cast<float>(segment) / static_cast<float>(segments);
            const float theta = u * 2.0f * kPi;
            const float sinTheta = std::sin(theta);
            const float cosTheta = std::cos(theta);
            const Vec3 normal{sinPhi * cosTheta, cosPhi, sinPhi * sinTheta};
            data.Vertices.push_back({
                normal,
                normal,
                {-sinTheta, 0.0f, cosTheta, 1.0f},
                {u, v}});
        }
    }

    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        for (std::uint32_t segment = 0; segment < segments; ++segment) {
            const std::uint32_t a = ring * static_cast<std::uint32_t>(rowSize) + segment;
            const std::uint32_t b = a + static_cast<std::uint32_t>(rowSize);
            const std::uint32_t c = b + 1u;
            const std::uint32_t d = a + 1u;
            // Cross products point outwards, matching the engine's CCW faces.
            // Skip only the degenerate half-quad at each pole.
            if (ring > 0) {
                data.Indices.insert(data.Indices.end(), {a, d, b});
            }
            if (ring + 1u < rings) {
                data.Indices.insert(data.Indices.end(), {b, d, c});
            }
        }
    }
    return data;
}

} // namespace astra
