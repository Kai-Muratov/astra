#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "core/Math.h"
#include "graphics/D3D.h"
#include "graphics/GpuMemory.h"
#include "graphics/Graphics.h"

namespace astra {

struct Vertex {
    Vec3 Position{};
    Vec3 Normal{0.0f, 1.0f, 0.0f};
    Vec4 Tangent{1.0f, 0.0f, 0.0f, 1.0f};
    Vec2 Uv{};
    Vec4 Color{1.0f, 1.0f, 1.0f, 1.0f};
    std::uint16_t Joints[4]{};
    Vec4 Weights{};

    static std::vector<D3D11_INPUT_ELEMENT_DESC> InputLayout();
};

struct InstanceData {
    Vec4 WorldRows[4];
    Vec4 NormalRows[3];
    Vec4 Color{1.0f, 1.0f, 1.0f, 1.0f};

    static InstanceData FromMatrix(const Mat4& world, const Mat4& normalWorld, const Vec4& color);
};

struct BoundingSphere {
    Vec3 Center{};
    float Radius = 0.0f;
};

struct PrimitiveData {
    std::vector<std::uint32_t> Indices;
    std::uint32_t MaterialIndex = 0;
    bool HasSkinning = false;
};

struct MeshData {
    std::vector<Vertex> Vertices;
    std::vector<PrimitiveData> Primitives;
    BoundingSphere Bounds{};
};

struct Primitive {
    ComPtr<ID3D11Buffer> IndexBuffer;
    std::uint32_t IndexCount = 0;
    std::uint32_t MaterialIndex = 0;
    bool HasSkinning = false;
};

class Mesh {
public:
    Mesh() = default;
    ~Mesh() = default;

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    void Create(Graphics& graphics, const MeshData& data);
    void TrackMemory(const std::shared_ptr<GpuMemoryTracker>& tracker);

    ID3D11Buffer* VertexBuffer() const { return m_vertexBuffer.Get(); }
    std::uint32_t VertexCount() const { return m_vertexCount; }
    std::uint32_t VertexStride() const { return sizeof(Vertex); }
    const std::vector<Primitive>& Primitives() const { return m_primitives; }
    const BoundingSphere& Bounds() const { return m_bounds; }
    std::uint64_t MemoryBytes() const { return m_memoryBytes; }

private:
    ComPtr<ID3D11Buffer> m_vertexBuffer;
    std::vector<Primitive> m_primitives;
    std::uint32_t m_vertexCount = 0;
    BoundingSphere m_bounds{};
    std::uint64_t m_memoryBytes = 0;
    std::unique_ptr<GpuMemoryAllocation> m_memoryAllocation;
};

static_assert(sizeof(Vertex) == 88, "Unexpected Vertex layout");
static_assert(offsetof(Vertex, Joints) == 64, "Joint offset must match HLSL input layout");
static_assert(sizeof(InstanceData) == 128, "Unexpected InstanceData layout");

} // namespace astra
