#include "scene/AssetImport.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#ifndef ASTRA_TEST_DATA_DIR
#define ASTRA_TEST_DATA_DIR "tests/data"
#endif

namespace {

int failures = 0;

void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float epsilon = 1.0e-4f) {
    return std::fabs(a - b) <= epsilon;
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary);
    stream << text;
    if (!stream) throw std::runtime_error("Could not write test fixture");
}

} // namespace

int main() {
    const std::filesystem::path data = ASTRA_TEST_DATA_DIR;
    const std::filesystem::path temporary = std::filesystem::temp_directory_path() /
        ("astra-asset-import-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(temporary);

    try {
        WriteText(temporary / "triangle.obj",
            "mtllib triangle.mtl\n"
            "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
            "vt 0 0\nvt 1 0\nvt 0 1\n"
            "vn 0 0 1\n"
            "usemtl painted\n"
            "f 1/1/1 2/2/1 3/3/1\n");
        WriteText(temporary / "triangle.mtl",
            "newmtl painted\n"
            "Kd 0.2 0.4 0.6\n"
            "Pm 0.75\n"
            "Pr 0.25\n"
            "map_Kd albedo.png\n");

        astra::AssetImporter importer;
        astra::ImportedAsset obj;
        std::string error;
        Expect(importer.Load(temporary / "triangle.obj", obj, error), "OBJ triangle imports");
        if (!error.empty()) std::cerr << "OBJ: " << error << '\n';
        Expect(obj.Meshes.size() == 1, "OBJ creates one mesh");
        if (!obj.Meshes.empty() && !obj.Meshes[0].Primitives.empty()) {
            const auto& primitive = obj.Meshes[0].Primitives[0];
            Expect(primitive.Indices.size() == 3, "OBJ triangle has three indices");
            Expect(primitive.Vertices.size() == 3, "OBJ triangle has three vertices");
            bool foundFlippedV = false;
            for (const auto& vertex : primitive.Vertices) {
                foundFlippedV = foundFlippedV || Near(vertex.Uv.y, 1.0f) || Near(vertex.Uv.y, 0.0f);
                Expect(std::isfinite(vertex.Position.x) && std::isfinite(vertex.Normal.z), "OBJ vertex data is finite");
            }
            Expect(foundFlippedV, "OBJ UVs remain finite after V flip");
        }
        Expect(!obj.Materials.empty(), "OBJ material is present");
        const auto painted = std::find_if(obj.Materials.begin(), obj.Materials.end(),
            [](const auto& material) { return material.Name == "painted"; });
        Expect(painted != obj.Materials.end(), "OBJ named material is present");
        if (painted != obj.Materials.end()) {
            const auto& material = *painted;
            Expect(Near(material.BaseColor.x, 0.2f) && Near(material.BaseColor.y, 0.4f),
                "OBJ diffuse color is imported");
            Expect(!material.Albedo.Path.empty() && material.Albedo.Path.filename() == "albedo.png",
                "OBJ texture path resolves beside the model");
            Expect(Near(material.Metallic, 0.75f) && Near(material.Roughness, 0.25f),
                "OBJ PBR Pm/Pr factors are imported");
        }

        astra::ImportedAsset box;
        Expect(importer.Load(data / "box.fbx", box, error), "binary FBX box imports: " + error);
        Expect(box.Meshes.size() == 1 && box.Nodes.size() >= 1, "FBX box has mesh and node hierarchy");
        if (!box.Meshes.empty() && !box.Meshes[0].Primitives.empty()) {
            Expect(box.Meshes[0].Primitives[0].Indices.size() == 36, "FBX box has twelve triangles");
        }

        astra::ImportedAsset pbr;
        Expect(importer.Load(data / "maxPbrMaterial_metalRough.fbx", pbr, error), "FBX PBR material imports: " + error);
        Expect(pbr.Materials.size() == 1, "FBX PBR material count");
        if (!pbr.Materials.empty()) {
            const auto& material = pbr.Materials[0];
            Expect(Near(material.Metallic, 0.25f), "3ds Max raw metalness overrides Phong approximation");
            Expect(Near(material.Roughness, 0.5f), "3ds Max raw roughness overrides Phong approximation");
            Expect(Near(material.NormalStrength, 0.75f), "3ds Max bump amount becomes normal strength");
            Expect(material.Albedo.Reference.find("albedo.png") != std::string::npos,
                "FBX base-color texture is retained");
            Expect(!material.MetallicMap.Empty() && !material.RoughnessMap.Empty() &&
                !material.OcclusionMap.Empty() && !material.Normal.Empty() &&
                !material.EmissiveMap.Empty() && !material.OpacityMap.Empty(),
                "FBX PBR texture slots include metal/rough/AO/normal/emission/opacity");
        }

        astra::ImportedAsset skinned;
        Expect(importer.Load(data / "animation_with_skeleton.fbx", skinned, error),
            "skinned FBX imports: " + error);
        Expect(skinned.Skins.size() == 1, "skinned FBX creates one skin");
        Expect(skinned.Animations.size() == 1, "skinned FBX creates one animation clip");
        Expect(!skinned.Meshes.empty() && skinned.Meshes[0].HasSkinning && skinned.Meshes[0].SkinIndex == 0,
            "FBX mesh references its skin");
        if (!skinned.Meshes.empty() && !skinned.Skins.empty()) {
            const auto& skin = skinned.Skins[0];
            Expect(!skin.Joints.empty() && skin.Joints.size() == skin.InverseBindMatrices.size(),
                "skin joints and inverse-bind matrices agree");
            std::size_t weightedVertices = 0;
            for (const auto& primitive : skinned.Meshes[0].Primitives) {
                Expect(primitive.HasSkinning, "FBX primitive retains its skinning flag for the GPU loader");
                for (const auto& vertex : primitive.Vertices) {
                    const float sum = vertex.Weights.x + vertex.Weights.y + vertex.Weights.z + vertex.Weights.w;
                    if (sum > 0.0f) {
                        ++weightedVertices;
                        Expect(Near(sum, 1.0f, 1.0e-3f), "skin weights are normalized");
                        const float weights[4] = {vertex.Weights.x, vertex.Weights.y, vertex.Weights.z, vertex.Weights.w};
                        for (int index = 0; index < 4; ++index) {
                            if (weights[index] > 0.0f) {
                                Expect(vertex.Joints[index] < skin.Joints.size(), "skin joint index is in range");
                            }
                        }
                    }
                }
            }
            Expect(weightedVertices > 0, "skinned FBX contains weighted vertices");
        }
        if (!skinned.Animations.empty()) {
            const auto& animation = skinned.Animations[0];
            Expect(animation.Duration > 0.0f && animation.Channels.size() >= 3,
                "FBX animation has duration and transform channels");
            for (const auto& channel : animation.Channels) {
                Expect(channel.NodeIndex >= 0 && channel.NodeIndex < static_cast<int>(skinned.Nodes.size()),
                    "animation channel targets a valid node");
                Expect(!channel.Times.empty() &&
                    channel.Values.size() == channel.Times.size() * channel.ComponentCount(),
                    "animation key times and values agree");
                const auto sample = astra::SampleAnimationChannel(channel, animation.Duration * 0.5f);
                Expect(sample.size() == channel.ComponentCount(), "animation channel samples at mid-point");
                for (float value : sample) Expect(std::isfinite(value), "animation sample is finite");
            }
        }

        astra::ImportedAsset unsupported;
        Expect(!importer.Load(temporary / "triangle.mtl", unsupported, error) && !error.empty(),
            "unsupported extensions fail with a useful error");
    } catch (const std::exception& exception) {
        std::cerr << "FAIL: unexpected exception: " << exception.what() << '\n';
        ++failures;
    }

    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    if (failures == 0) std::cout << "All asset import tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
