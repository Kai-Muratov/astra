#include "scene/ProceduralSphere.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

bool Near(float left, float right, float tolerance = 1.0e-5f) {
    return std::fabs(left - right) <= tolerance;
}

bool Near(const astra::Vec3& left, const astra::Vec3& right, float tolerance = 1.0e-5f) {
    return Near(left.x, right.x, tolerance) && Near(left.y, right.y, tolerance) &&
        Near(left.z, right.z, tolerance);
}

} // namespace

int main() {
    int failures = 0;
    auto expect = [&](bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };

    const astra::ProceduralSphereData sphere = astra::CreateProceduralSphere();
    expect(sphere.Vertices.size() == 17u * 33u, "default sphere has seam/pole-aware vertex count");
    expect(sphere.Indices.size() == 32u * (16u - 1u) * 6u,
        "default sphere excludes two degenerate pole triangles per segment");
    expect(sphere.Indices.size() % 3u == 0, "sphere indices form complete triangles");

    bool verticesValid = true;
    bool seamValid = true;
    for (const auto& vertex : sphere.Vertices) {
        verticesValid = verticesValid && Near(astra::Length(vertex.Position), 1.0f) &&
            Near(vertex.Position, vertex.Normal) && Near(astra::Length(vertex.Normal), 1.0f) &&
            Near(astra::Length(astra::Vec3{vertex.Tangent.x, vertex.Tangent.y, vertex.Tangent.z}), 1.0f) &&
            Near(astra::Dot(vertex.Normal,
                astra::Vec3{vertex.Tangent.x, vertex.Tangent.y, vertex.Tangent.z}), 0.0f) &&
            Near(vertex.Tangent.w, 1.0f) && vertex.Uv.x >= 0.0f && vertex.Uv.x <= 1.0f &&
            vertex.Uv.y >= 0.0f && vertex.Uv.y <= 1.0f;
    }
    for (std::uint32_t ring = 0; ring <= 16; ++ring) {
        const auto& first = sphere.Vertices[ring * 33u];
        const auto& last = sphere.Vertices[ring * 33u + 32u];
        seamValid = seamValid && Near(first.Position, last.Position) &&
            Near(first.Uv.x, 0.0f) && Near(last.Uv.x, 1.0f);
    }
    expect(verticesValid, "positions/normals are unit, tangents are orthonormal and UVs are normalized");
    expect(seamValid, "duplicated seam vertices share positions but retain distinct U coordinates");

    bool indicesValid = true;
    bool trianglesValid = true;
    for (std::size_t index = 0; index < sphere.Indices.size(); index += 3) {
        const std::uint32_t ia = sphere.Indices[index];
        const std::uint32_t ib = sphere.Indices[index + 1];
        const std::uint32_t ic = sphere.Indices[index + 2];
        if (ia >= sphere.Vertices.size() || ib >= sphere.Vertices.size() || ic >= sphere.Vertices.size()) {
            indicesValid = false;
            continue;
        }
        const auto& a = sphere.Vertices[ia];
        const auto& b = sphere.Vertices[ib];
        const auto& c = sphere.Vertices[ic];
        const astra::Vec3 cross = astra::Cross(b.Position - a.Position, c.Position - a.Position);
        const astra::Vec3 normalSum = a.Normal + b.Normal + c.Normal;
        trianglesValid = trianglesValid && astra::Length(cross) > 1.0e-8f &&
            astra::Dot(cross, normalSum) > 0.0f;
    }
    expect(indicesValid, "every sphere index addresses an existing vertex");
    expect(trianglesValid, "all triangles are nondegenerate and wound outwards");

    for (std::uint32_t segment = 0; segment <= 32; ++segment) {
        const auto& top = sphere.Vertices[segment];
        const auto& bottom = sphere.Vertices[16u * 33u + segment];
        expect(Near(top.Position, {0.0f, 1.0f, 0.0f}), "top pole vertices share one position");
        expect(Near(bottom.Position, {0.0f, -1.0f, 0.0f}), "bottom pole vertices share one position");
    }

    const auto small = astra::CreateProceduralSphere(8, 4);
    expect(small.Vertices.size() == 45u && small.Indices.size() == 144u,
        "tessellation parameters control vertices and nondegenerate indices");
    auto expectInvalid = [&](std::uint32_t segments, std::uint32_t rings, const char* message) {
        bool threw = false;
        try {
            (void)astra::CreateProceduralSphere(segments, rings);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        expect(threw, message);
    };
    expectInvalid(2, 16, "too few segments are rejected");
    expectInvalid(32, 1, "too few rings are rejected");
    expectInvalid(257, 16, "excessive segments are rejected");
    expectInvalid(32, 129, "excessive rings are rejected");

    if (failures == 0) std::cout << "All procedural sphere tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
