#pragma once

#include <array>

#include "core/Math.h"

namespace astra {

struct Plane {
    Vec3 Normal{};
    float Distance = 0.0f;

    float SignedDistance(const Vec3& point) const { return Dot(Normal, point) + Distance; }
};

class Frustum {
public:
    // Extracts six planes from a conventional column-vector view-projection.
    explicit Frustum(const Mat4& viewProjection = Mat4::Identity()) {
        Extract(viewProjection);
    }

    void Extract(const Mat4& matrix) {
        const auto row = [&matrix](std::size_t index) {
            return Vec4{matrix.At(index, 0), matrix.At(index, 1), matrix.At(index, 2), matrix.At(index, 3)};
        };
        const Vec4 r0 = row(0);
        const Vec4 r1 = row(1);
        const Vec4 r2 = row(2);
        const Vec4 r3 = row(3);

        SetPlane(0, {r3.x + r0.x, r3.y + r0.y, r3.z + r0.z}, r3.w + r0.w); // left
        SetPlane(1, {r3.x - r0.x, r3.y - r0.y, r3.z - r0.z}, r3.w - r0.w); // right
        SetPlane(2, {r3.x + r1.x, r3.y + r1.y, r3.z + r1.z}, r3.w + r1.w); // bottom
        SetPlane(3, {r3.x - r1.x, r3.y - r1.y, r3.z - r1.z}, r3.w - r1.w); // top
        SetPlane(4, {r2.x, r2.y, r2.z}, r2.w);                             // near: z >= 0
        SetPlane(5, {r3.x - r2.x, r3.y - r2.y, r3.z - r2.z}, r3.w - r2.w); // far
    }

    bool Intersects(const Vec3& center, float radius) const {
        for (const Plane& plane : m_planes) {
            if (plane.SignedDistance(center) < -radius) {
                return false;
            }
        }
        return true;
    }

private:
    void SetPlane(std::size_t index, const Vec3& normal, float distance) {
        const float length = Length(normal);
        if (length > kEpsilon) {
            m_planes[index] = {normal / length, distance / length};
        } else {
            m_planes[index] = {normal, distance};
        }
    }

    std::array<Plane, 6> m_planes{};
};

} // namespace astra
