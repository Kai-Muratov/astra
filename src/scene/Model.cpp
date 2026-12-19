#include "scene/Model.h"

#include <array>

#include "graphics/ResourceManager.h"
#include "scene/Material.h"
#include "scene/ProceduralSphere.h"

namespace astra {
namespace {

struct Face {
    Vec3 Normal;
    Vec4 Tangent;
    std::array<Vec3, 4> Positions;
};

std::shared_ptr<Model> CreateProcedural(ResourceManager& resources,
    const std::shared_ptr<Material>& material, const std::string& key, const MeshData& data) {
    auto model = std::make_shared<Model>();
    model->Materials.push_back(material ? material : std::make_shared<Material>());
    model->Meshes.push_back({resources.CreateMesh(key, data), false});
    model->Nodes.resize(1);
    model->Nodes[0].Name = "Root";
    model->Nodes[0].Mesh = 0;
    return model;
}

} // namespace

std::shared_ptr<Model> Model::CreateCube(ResourceManager& resources,
    const std::shared_ptr<Material>& material) {
    const std::array<Face, 6> faces = {{
        {{0, 0, 1}, {1, 0, 0, 1}, {{{-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}}}},
        {{0, 0, -1}, {-1, 0, 0, 1}, {{{0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}}}},
        {{1, 0, 0}, {0, 0, -1, 1}, {{{0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}}}},
        {{-1, 0, 0}, {0, 0, 1, 1}, {{{-0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, -0.5f}}}},
        {{0, 1, 0}, {1, 0, 0, 1}, {{{-0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}}}},
        {{0, -1, 0}, {1, 0, 0, 1}, {{{-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}}}},
    }};
    const std::array<Vec2, 4> uvs = {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}};

    MeshData data;
    data.Vertices.reserve(faces.size() * 4);
    data.Primitives.resize(1);
    data.Primitives[0].Indices.reserve(faces.size() * 6);
    for (const Face& face : faces) {
        const std::uint32_t base = static_cast<std::uint32_t>(data.Vertices.size());
        for (std::size_t index = 0; index < 4; ++index) {
            Vertex vertex;
            vertex.Position = face.Positions[index];
            vertex.Normal = face.Normal;
            vertex.Tangent = face.Tangent;
            vertex.Uv = uvs[index];
            data.Vertices.push_back(vertex);
        }
        for (std::uint32_t index : {0u, 1u, 2u, 0u, 2u, 3u}) {
            data.Primitives[0].Indices.push_back(base + index);
        }
    }
    return CreateProcedural(resources, material, "__procedural_cube_v1", data);
}

std::shared_ptr<Model> Model::CreatePlane(ResourceManager& resources,
    const std::shared_ptr<Material>& material) {
    MeshData data;
    data.Vertices = {
        {{-10.0f, 0.0f, 10.0f}, {0, 1, 0}, {1, 0, 0, 1}, {0, 1}, {1, 1, 1, 1}, {}, {}},
        {{10.0f, 0.0f, 10.0f}, {0, 1, 0}, {1, 0, 0, 1}, {1, 1}, {1, 1, 1, 1}, {}, {}},
        {{10.0f, 0.0f, -10.0f}, {0, 1, 0}, {1, 0, 0, 1}, {1, 0}, {1, 1, 1, 1}, {}, {}},
        {{-10.0f, 0.0f, -10.0f}, {0, 1, 0}, {1, 0, 0, 1}, {0, 0}, {1, 1, 1, 1}, {}, {}},
    };
    data.Primitives.resize(1);
    data.Primitives[0].Indices = {0, 1, 2, 0, 2, 3};
    return CreateProcedural(resources, material, "__procedural_plane_v1", data);
}

std::shared_ptr<Model> Model::CreateSphere(ResourceManager& resources,
    const std::shared_ptr<Material>& material, std::uint32_t segments, std::uint32_t rings) {
    const ProceduralSphereData sphere = CreateProceduralSphere(segments, rings);
    MeshData data;
    data.Vertices.reserve(sphere.Vertices.size());
    for (const ProceduralSphereVertex& source : sphere.Vertices) {
        Vertex vertex;
        vertex.Position = source.Position;
        vertex.Normal = source.Normal;
        vertex.Tangent = source.Tangent;
        vertex.Uv = source.Uv;
        data.Vertices.push_back(vertex);
    }
    data.Primitives.resize(1);
    data.Primitives[0].Indices = sphere.Indices;
    const std::string key = "__procedural_sphere_" + std::to_string(segments) + "x" +
        std::to_string(rings) + "_v1";
    return CreateProcedural(resources, material, key, data);
}

} // namespace astra
