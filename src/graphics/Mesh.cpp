#include "graphics/Mesh.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace astra {

std::vector<D3D11_INPUT_ELEMENT_DESC> Vertex::InputLayout() {
    std::vector<D3D11_INPUT_ELEMENT_DESC> layout = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Position)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Normal)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Tangent)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Uv)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Color)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"JOINTS", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, static_cast<UINT>(offsetof(Vertex, Joints)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"WEIGHTS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, Weights)), D3D11_INPUT_PER_VERTEX_DATA, 0},

        {"WORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"WORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"WORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"WORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLOR", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    return layout;
}

InstanceData InstanceData::FromMatrix(const Mat4& world, const Mat4& normalWorld, const Vec4& color) {
    InstanceData result;
    for (std::size_t row = 0; row < 4; ++row) {
        result.WorldRows[row] = {
            world.At(row, 0), world.At(row, 1), world.At(row, 2), world.At(row, 3)
        };
    }
    for (std::size_t row = 0; row < 3; ++row) {
        result.NormalRows[row] = {
            normalWorld.At(row, 0), normalWorld.At(row, 1), normalWorld.At(row, 2), 0.0f
        };
    }
    result.Color = color;
    return result;
}

void Mesh::Create(Graphics& graphics, const MeshData& data) {
    if (data.Vertices.empty() || data.Primitives.empty()) {
        throw std::runtime_error("Cannot create an empty mesh");
    }

    D3D11_BUFFER_DESC vertexDescription{};
    vertexDescription.ByteWidth = static_cast<UINT>(data.Vertices.size() * sizeof(Vertex));
    vertexDescription.Usage = D3D11_USAGE_IMMUTABLE;
    vertexDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vertexData{};
    vertexData.pSysMem = data.Vertices.data();
    ThrowIfFailed(
        graphics.Device()->CreateBuffer(&vertexDescription, &vertexData, m_vertexBuffer.Put()),
        "ID3D11Device::CreateBuffer(vertices)");
    m_vertexCount = static_cast<std::uint32_t>(data.Vertices.size());

    m_primitives.clear();
    m_primitives.reserve(data.Primitives.size());
    m_memoryBytes = data.Vertices.size() * sizeof(Vertex);
    for (const PrimitiveData& source : data.Primitives) {
        if (source.Indices.empty()) {
            continue;
        }
        Primitive primitive;
        primitive.IndexCount = static_cast<std::uint32_t>(source.Indices.size());
        primitive.MaterialIndex = source.MaterialIndex;
        primitive.HasSkinning = source.HasSkinning;

        D3D11_BUFFER_DESC indexDescription{};
        indexDescription.ByteWidth = static_cast<UINT>(source.Indices.size() * sizeof(std::uint32_t));
        indexDescription.Usage = D3D11_USAGE_IMMUTABLE;
        indexDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA indexData{};
        indexData.pSysMem = source.Indices.data();
        ThrowIfFailed(
            graphics.Device()->CreateBuffer(&indexDescription, &indexData, primitive.IndexBuffer.Put()),
            "ID3D11Device::CreateBuffer(indices)");
        m_memoryBytes += source.Indices.size() * sizeof(std::uint32_t);
        m_primitives.push_back(std::move(primitive));
    }

    if (m_primitives.empty()) {
        throw std::runtime_error("Mesh has no non-empty primitives");
    }

    m_bounds = data.Bounds;
    if (m_bounds.Radius <= 0.0f) {
        Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        Vec3 maximum{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        for (const Vertex& vertex : data.Vertices) {
            minimum = Min(minimum, vertex.Position);
            maximum = Max(maximum, vertex.Position);
        }
        m_bounds.Center = (minimum + maximum) * 0.5f;
        float radiusSquared = 0.0f;
        for (const Vertex& vertex : data.Vertices) {
            radiusSquared = std::max(radiusSquared, LengthSquared(vertex.Position - m_bounds.Center));
        }
        m_bounds.Radius = std::sqrt(radiusSquared);
    }
}

void Mesh::TrackMemory(const std::shared_ptr<GpuMemoryTracker>& tracker) {
    m_memoryAllocation = std::make_unique<GpuMemoryAllocation>(tracker, GpuResourceKind::Mesh, m_memoryBytes);
}

} // namespace astra
