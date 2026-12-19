#include "scene/AssetImport.h"

#include <assimp/Importer.hpp>
#include <assimp/cimport.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "core/Log.h"
#include "scene/Skinning.h"

namespace astra {
namespace {

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension;
}

Mat4 ConvertMatrix(const aiMatrix4x4& source) {
    Mat4 result;
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            // Assimp and Astra both store mathematical rows consecutively and
            // use translation in column 3.
            result.At(row, column) = static_cast<float>(source[row][column]);
        }
    }
    return result;
}

Vec3 ConvertVector(const aiVector3D& value) {
    return {static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z)};
}

Vec4 ConvertColor(const aiColor4D& value) {
    return {static_cast<float>(value.r), static_cast<float>(value.g),
        static_cast<float>(value.b), static_cast<float>(value.a)};
}

float GetWeight(const Vec4& weights, int index) {
    switch (index) {
    case 0: return weights.x;
    case 1: return weights.y;
    case 2: return weights.z;
    default: return weights.w;
    }
}

void SetWeight(Vec4& weights, int index, float value) {
    switch (index) {
    case 0: weights.x = value; break;
    case 1: weights.y = value; break;
    case 2: weights.z = value; break;
    default: weights.w = value; break;
    }
}

void AddBoneWeight(ImportedVertex& vertex, std::uint16_t joint, float weight) {
    if (!(weight > 0.0f)) return;
    int slot = -1;
    for (int index = 0; index < 4; ++index) {
        if (GetWeight(vertex.Weights, index) <= 0.0f) {
            slot = index;
            break;
        }
    }
    if (slot < 0) {
        slot = 0;
        for (int index = 1; index < 4; ++index) {
            if (GetWeight(vertex.Weights, index) < GetWeight(vertex.Weights, slot)) slot = index;
        }
        if (weight <= GetWeight(vertex.Weights, slot)) return;
    }
    vertex.Joints[slot] = joint;
    SetWeight(vertex.Weights, slot, weight);
}

std::string TextureCacheKey(const std::string& modelKey, const std::string& reference) {
    return modelKey + "#assimp-texture:" + reference;
}

} // namespace

bool AssetImporter::IsSupported(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".obj" || extension == ".fbx";
}

bool AssetImporter::Load(const std::filesystem::path& path, ImportedAsset& output,
    std::string& error) const {
    output = {};
    error.clear();
    const std::string extension = LowerExtension(path);
    if (!IsSupported(path)) {
        error = "Supported Assimp formats are .obj and .fbx";
        return false;
    }

    try {
        const std::filesystem::path absolutePath = std::filesystem::absolute(path).lexically_normal();
        Assimp::Importer importer;
        unsigned int flags = aiProcess_Triangulate |
            aiProcess_SortByPType |
            aiProcess_JoinIdenticalVertices |
            aiProcess_GenSmoothNormals |
            aiProcess_FindInvalidData;
        // OBJ stores V from the bottom; Astra/D3D textures use the top-left
        // origin. FBX is kept in its native Assimp coordinate convention.
        if (extension == ".obj") flags |= aiProcess_FlipUVs;

        const aiScene* scene = importer.ReadFile(absolutePath.string(), flags);
        if (!scene) {
            error = importer.GetErrorString();
            return false;
        }
        if ((scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0 || !scene->mRootNode) {
            error = "Assimp returned an incomplete scene";
            return false;
        }

        const std::string cacheKey = absolutePath.generic_string();
        output.CacheKey = cacheKey;
        const std::filesystem::path modelDirectory = absolutePath.parent_path();

        auto readTexture = [&](const aiMaterial* material, aiTextureType type,
            unsigned int index = 0) -> ImportedTexture {
            ImportedTexture result;
            if (!material) return result;
            aiString reference;
            if (aiGetMaterialString(material, AI_MATKEY_TEXTURE(type, index), &reference) != AI_SUCCESS) {
                return result;
            }
            result.Reference = reference.C_Str();
            if (result.Reference.empty()) return {};
            result.CacheKey = TextureCacheKey(cacheKey, result.Reference);

            if (result.Reference[0] == '*' && scene->mNumTextures > 0) {
                char* end = nullptr;
                const unsigned long textureIndex = std::strtoul(result.Reference.c_str() + 1, &end, 10);
                if (!end || *end != '\0' || textureIndex >= scene->mNumTextures) {
                    Log::Warn("Invalid embedded texture reference '" + result.Reference + "' in " + path.string());
                    return {};
                }
                const aiTexture* texture = scene->mTextures[textureIndex];
                if (!texture || !texture->pcData) return {};
                result.CacheKey = TextureCacheKey(cacheKey, "*" + std::to_string(textureIndex));
                if (texture->mHeight == 0) {
                    const auto* bytes = reinterpret_cast<const std::uint8_t*>(texture->pcData);
                    result.CompressedBytes.assign(bytes, bytes + texture->mWidth);
                } else {
                    result.Width = texture->mWidth;
                    result.Height = texture->mHeight;
                    const std::size_t pixelCount = static_cast<std::size_t>(result.Width) * result.Height;
                    result.RgbaBytes.resize(pixelCount * 4);
                    for (std::size_t pixel = 0; pixel < pixelCount; ++pixel) {
                        const aiTexel& source = texture->pcData[pixel];
                        result.RgbaBytes[pixel * 4] = source.r;
                        result.RgbaBytes[pixel * 4 + 1] = source.g;
                        result.RgbaBytes[pixel * 4 + 2] = source.b;
                        result.RgbaBytes[pixel * 4 + 3] = source.a;
                    }
                }
                return result;
            }

            std::string nativeReference = result.Reference;
            std::replace(nativeReference.begin(), nativeReference.end(), '\\', '/');
            std::filesystem::path texturePath(nativeReference);
            result.Path = texturePath.is_absolute()
                ? texturePath.lexically_normal()
                : (modelDirectory / texturePath).lexically_normal();
            return result;
        };

        output.Materials.resize(scene->mNumMaterials);
        for (unsigned int index = 0; index < scene->mNumMaterials; ++index) {
            const aiMaterial* source = scene->mMaterials[index];
            ImportedMaterial& target = output.Materials[index];
            aiString name;
            if (source && aiGetMaterialString(source, AI_MATKEY_NAME, &name) == AI_SUCCESS) {
                target.Name = name.C_Str();
            }
            if (target.Name.empty()) target.Name = "Material" + std::to_string(index);
            if (!source) continue;

            aiColor4D color;
            if (aiGetMaterialColor(source, AI_MATKEY_BASE_COLOR, &color) == AI_SUCCESS ||
                aiGetMaterialColor(source, AI_MATKEY_COLOR_DIFFUSE, &color) == AI_SUCCESS) {
                target.BaseColor = ConvertColor(color);
            }
            // 3ds Max FBX exports the authoritative PBR values as raw
            // properties while also writing approximate classic Phong values.
            if (aiGetMaterialColor(source, "$raw.3dsMax|main|basecolor", aiTextureType_NONE, 0, &color) == AI_SUCCESS) {
                target.BaseColor = ConvertColor(color);
            }
            float opacity = 1.0f;
            if (aiGetMaterialFloat(source, AI_MATKEY_OPACITY, &opacity) == AI_SUCCESS) {
                target.BaseColor.w *= Saturate(opacity);
            }
            float scalar = 0.0f;
            if (aiGetMaterialFloat(source, AI_MATKEY_METALLIC_FACTOR, &scalar) == AI_SUCCESS) {
                target.Metallic = Saturate(scalar);
            }
            bool hasRoughness = aiGetMaterialFloat(source, AI_MATKEY_ROUGHNESS_FACTOR, &scalar) == AI_SUCCESS;
            if (hasRoughness) {
                target.Roughness = Saturate(scalar);
            } else if (aiGetMaterialFloat(source, AI_MATKEY_GLOSSINESS_FACTOR, &scalar) == AI_SUCCESS) {
                target.Roughness = 1.0f - Saturate(scalar);
                hasRoughness = true;
            } else if (aiGetMaterialFloat(source, AI_MATKEY_SHININESS, &scalar) == AI_SUCCESS) {
                // Classic Phong has no metallic/roughness workflow. This is a
                // deliberately documented approximation, not a false PBR map.
                target.Roughness = Saturate(std::sqrt(2.0f / (std::max(0.0f, scalar) + 2.0f)));
            }
            if (aiGetMaterialFloat(source, "$raw.3dsMax|main|metalness", aiTextureType_NONE, 0, &scalar) == AI_SUCCESS) {
                target.Metallic = Saturate(scalar);
            }
            if (aiGetMaterialFloat(source, "$raw.3dsMax|main|roughness", aiTextureType_NONE, 0, &scalar) == AI_SUCCESS) {
                target.Roughness = Saturate(scalar);
                hasRoughness = true;
            } else if (aiGetMaterialFloat(source, "$raw.3dsMax|main|glossiness", aiTextureType_NONE, 0, &scalar) == AI_SUCCESS) {
                target.Roughness = 1.0f - Saturate(scalar);
                hasRoughness = true;
            }
            if (aiGetMaterialFloat(source, "$raw.3dsMax|main|bump_map_amt", aiTextureType_NONE, 0, &scalar) == AI_SUCCESS) {
                target.NormalStrength = std::max(0.0f, scalar);
            }
            if (aiGetMaterialColor(source, AI_MATKEY_COLOR_EMISSIVE, &color) == AI_SUCCESS) {
                const Vec4 emission = ConvertColor(color);
                target.Emission = {emission.x, emission.y, emission.z};
            }
            if (aiGetMaterialColor(source, "$raw.3dsMax|main|emit_color", aiTextureType_NONE, 0, &color) == AI_SUCCESS) {
                const Vec4 emission = ConvertColor(color);
                target.Emission = {emission.x, emission.y, emission.z};
            }
            if (aiGetMaterialFloat(source, AI_MATKEY_EMISSIVE_INTENSITY, &scalar) == AI_SUCCESS) {
                target.EmissiveIntensity = std::max(0.0f, scalar);
            }
            int integer = 0;
            if (aiGetMaterialInteger(source, AI_MATKEY_TWOSIDED, &integer) == AI_SUCCESS) {
                target.DoubleSided = integer != 0;
            }
            if (aiGetMaterialInteger(source, "$raw.3dsMax|main|useGlossiness", aiTextureType_NONE, 0, &integer) == AI_SUCCESS) {
                target.InvertRoughnessMap = integer == 1;
            }
            if (target.BaseColor.w < 0.999f) target.Mode = ImportedAlphaMode::Blend;

            target.Albedo = readTexture(source, aiTextureType_BASE_COLOR);
            if (target.Albedo.Empty()) target.Albedo = readTexture(source, aiTextureType_DIFFUSE);
            target.Normal = readTexture(source, aiTextureType_NORMALS);
            if (target.Normal.Empty()) target.Normal = readTexture(source, aiTextureType_NORMAL_CAMERA);
            if (target.Normal.Empty()) target.Normal = readTexture(source, aiTextureType_HEIGHT);
            target.MetallicMap = readTexture(source, aiTextureType_METALNESS);
            target.RoughnessMap = readTexture(source, aiTextureType_DIFFUSE_ROUGHNESS);
            if (target.RoughnessMap.Empty()) {
                target.RoughnessMap = readTexture(source, aiTextureType_SHININESS);
                target.InvertRoughnessMap = !target.RoughnessMap.Empty();
            }
            target.OcclusionMap = readTexture(source, aiTextureType_AMBIENT_OCCLUSION);
            if (target.OcclusionMap.Empty()) target.OcclusionMap = readTexture(source, aiTextureType_AMBIENT);
            target.EmissiveMap = readTexture(source, aiTextureType_EMISSIVE);
            if (target.EmissiveMap.Empty()) target.EmissiveMap = readTexture(source, aiTextureType_EMISSION_COLOR);
            target.OpacityMap = readTexture(source, aiTextureType_OPACITY);
            if (!target.OpacityMap.Empty()) target.Mode = ImportedAlphaMode::Blend;
            (void)hasRoughness;

            aiUVTransform transform;
            if (aiGetMaterialUVTransform(source, AI_MATKEY_UVTRANSFORM(aiTextureType_DIFFUSE, 0), &transform) == AI_SUCCESS) {
                target.UvOffset = {static_cast<float>(transform.mTranslation.x), static_cast<float>(transform.mTranslation.y)};
                target.UvScale = {static_cast<float>(transform.mScaling.x), static_cast<float>(transform.mScaling.y)};
                if (std::fabs(static_cast<float>(transform.mRotation)) > kEpsilon) {
                    Log::Warn("UV rotation is approximated as unsupported for material " + target.Name);
                }
            }
        }
        if (output.Materials.empty()) output.Materials.emplace_back();

        std::unordered_map<std::string, int> nodeByName;
        std::function<int(const aiNode*, int)> addNode = [&](const aiNode* source, int parent) -> int {
            const int index = static_cast<int>(output.Nodes.size());
            output.Nodes.emplace_back();
            ImportedNode& target = output.Nodes.back();
            target.Name = source->mName.C_Str();
            if (target.Name.empty()) target.Name = "Node" + std::to_string(index);
            target.Parent = parent;
            const std::string lookupName = source->mName.C_Str();
            if (!lookupName.empty() && nodeByName.find(lookupName) == nodeByName.end()) {
                nodeByName[lookupName] = index;
            }
            const Mat4 transform = ConvertMatrix(source->mTransformation);
            DecomposeTRS(transform, target.Translation, target.Rotation, target.Scale);
            for (unsigned int mesh = 0; mesh < source->mNumMeshes; ++mesh) {
                target.Meshes.push_back(static_cast<int>(source->mMeshes[mesh]));
            }
            // emplace_back may reallocate, so do not retain target across recursion.
            for (unsigned int child = 0; child < source->mNumChildren; ++child) {
                const int childIndex = addNode(source->mChildren[child], index);
                output.Nodes[index].Children.push_back(childIndex);
            }
            return index;
        };
        addNode(scene->mRootNode, -1);

        std::vector<int> meshRemap(scene->mNumMeshes, -1);
        output.Meshes.reserve(scene->mNumMeshes);
        for (unsigned int meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
            const aiMesh* source = scene->mMeshes[meshIndex];
            if (!source || source->mNumVertices == 0 || source->mNumFaces == 0) continue;

            ImportedMesh mesh;
            mesh.Name = source->mName.C_Str();
            if (mesh.Name.empty()) mesh.Name = "Mesh" + std::to_string(meshIndex);
            ImportedPrimitive primitive;
            primitive.MaterialIndex = source->mMaterialIndex < output.Materials.size()
                ? source->mMaterialIndex : 0;
            primitive.Vertices.resize(source->mNumVertices);
            for (unsigned int vertexIndex = 0; vertexIndex < source->mNumVertices; ++vertexIndex) {
                ImportedVertex& target = primitive.Vertices[vertexIndex];
                target.Position = ConvertVector(source->mVertices[vertexIndex]);
                if (source->mNormals) target.Normal = Normalize(ConvertVector(source->mNormals[vertexIndex]));
                if (source->mTangents) {
                    const Vec3 tangent = ConvertVector(source->mTangents[vertexIndex]);
                    const float sign = source->mBitangents
                        ? (Dot(Cross(target.Normal, tangent), ConvertVector(source->mBitangents[vertexIndex])) < 0.0f ? -1.0f : 1.0f)
                        : 1.0f;
                    target.Tangent = {tangent, sign};
                    target.HasTangent = true;
                }
                if (source->mTextureCoords[0]) {
                    target.Uv = {static_cast<float>(source->mTextureCoords[0][vertexIndex].x),
                        static_cast<float>(source->mTextureCoords[0][vertexIndex].y)};
                }
                if (source->mColors[0]) target.Color = ConvertColor(source->mColors[0][vertexIndex]);
            }
            for (unsigned int faceIndex = 0; faceIndex < source->mNumFaces; ++faceIndex) {
                const aiFace& face = source->mFaces[faceIndex];
                if (face.mNumIndices < 3) continue;
                for (unsigned int corner = 1; corner + 1 < face.mNumIndices; ++corner) {
                    const unsigned int indices[3] = {face.mIndices[0], face.mIndices[corner], face.mIndices[corner + 1]};
                    for (unsigned int index : indices) {
                        if (index >= source->mNumVertices) throw std::runtime_error("Assimp mesh index is out of range");
                        primitive.Indices.push_back(index);
                    }
                }
            }
            if (primitive.Indices.empty()) continue;

            if (source->mNumBones > 0) {
                if (source->mNumBones > kMaxSkinJoints) {
                    throw std::runtime_error("Mesh '" + mesh.Name + "' exceeds Astra's 64-joint palette");
                }
                mesh.HasSkinning = true;
                mesh.SkinIndex = static_cast<int>(output.Skins.size());
                primitive.HasSkinning = true;
                ImportedSkin skin;
                skin.Joints.reserve(source->mNumBones);
                skin.InverseBindMatrices.reserve(source->mNumBones);
                for (unsigned int boneIndex = 0; boneIndex < source->mNumBones; ++boneIndex) {
                    const aiBone* bone = source->mBones[boneIndex];
                    const std::string boneName = bone->mName.C_Str();
                    const auto found = nodeByName.find(boneName);
                    if (found == nodeByName.end()) {
                        throw std::runtime_error("Skin bone '" + boneName + "' has no scene node");
                    }
                    skin.Joints.push_back(found->second);
                    skin.InverseBindMatrices.push_back(ConvertMatrix(bone->mOffsetMatrix));
                    for (unsigned int weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex) {
                        const aiVertexWeight& weight = bone->mWeights[weightIndex];
                        if (weight.mVertexId >= primitive.Vertices.size()) {
                            throw std::runtime_error("Skin weight vertex is out of range");
                        }
                        AddBoneWeight(primitive.Vertices[weight.mVertexId],
                            static_cast<std::uint16_t>(boneIndex), weight.mWeight);
                    }
                }
                for (ImportedVertex& vertex : primitive.Vertices) {
                    const float sum = vertex.Weights.x + vertex.Weights.y + vertex.Weights.z + vertex.Weights.w;
                    if (sum > kEpsilon) {
                        vertex.Weights.x /= sum; vertex.Weights.y /= sum;
                        vertex.Weights.z /= sum; vertex.Weights.w /= sum;
                    }
                }
                output.Skins.push_back(std::move(skin));
            }
            mesh.Primitives.push_back(std::move(primitive));
            meshRemap[meshIndex] = static_cast<int>(output.Meshes.size());
            output.Meshes.push_back(std::move(mesh));
        }
        for (ImportedNode& node : output.Nodes) {
            std::vector<int> remapped;
            for (int mesh : node.Meshes) {
                if (mesh >= 0 && mesh < static_cast<int>(meshRemap.size()) && meshRemap[mesh] >= 0) {
                    remapped.push_back(meshRemap[mesh]);
                }
            }
            node.Meshes = std::move(remapped);
        }
        if (output.Meshes.empty()) {
            error = "The file contains no supported triangle meshes";
            output = {};
            return false;
        }

        output.Animations.resize(scene->mNumAnimations);
        for (unsigned int animationIndex = 0; animationIndex < scene->mNumAnimations; ++animationIndex) {
            const aiAnimation* source = scene->mAnimations[animationIndex];
            AnimationClip& target = output.Animations[animationIndex];
            target.Name = source->mName.C_Str();
            if (target.Name.empty()) target.Name = "Animation" + std::to_string(animationIndex);
            const double ticksPerSecond = source->mTicksPerSecond > 0.0 ? source->mTicksPerSecond : 25.0;
            target.Duration = static_cast<float>(source->mDuration / ticksPerSecond);

            auto findNode = [&](const aiString& name) -> int {
                const auto found = nodeByName.find(name.C_Str());
                return found != nodeByName.end() ? found->second : -1;
            };
            auto appendChannel = [&](int nodeIndex, AnimationPath path,
                unsigned int keyCount, const auto* keys, auto&& appendValue) {
                if (nodeIndex < 0 || keyCount == 0 || !keys) return;
                AnimationChannel channel;
                channel.NodeIndex = nodeIndex;
                channel.Path = path;
                channel.Times.reserve(keyCount);
                channel.Values.reserve(static_cast<std::size_t>(keyCount) * channel.ComponentCount());
                for (unsigned int key = 0; key < keyCount; ++key) {
                    const double time = static_cast<double>(keys[key].mTime) / ticksPerSecond;
                    channel.Times.push_back(static_cast<float>(time));
                    appendValue(channel.Values, keys[key]);
                    target.Duration = std::max(target.Duration, static_cast<float>(time));
                }
                target.Channels.push_back(std::move(channel));
            };

            for (unsigned int channelIndex = 0; channelIndex < source->mNumChannels; ++channelIndex) {
                const aiNodeAnim* channel = source->mChannels[channelIndex];
                const int nodeIndex = findNode(channel->mNodeName);
                appendChannel(nodeIndex, AnimationPath::Translation,
                    channel->mNumPositionKeys, channel->mPositionKeys,
                    [](std::vector<float>& values, const aiVectorKey& key) {
                        const Vec3 value = ConvertVector(key.mValue);
                        values.insert(values.end(), {value.x, value.y, value.z});
                    });
                appendChannel(nodeIndex, AnimationPath::Rotation,
                    channel->mNumRotationKeys, channel->mRotationKeys,
                    [](std::vector<float>& values, const aiQuatKey& key) {
                        const Quat value = Normalize({static_cast<float>(key.mValue.x),
                            static_cast<float>(key.mValue.y), static_cast<float>(key.mValue.z),
                            static_cast<float>(key.mValue.w)});
                        values.insert(values.end(), {value.x, value.y, value.z, value.w});
                    });
                appendChannel(nodeIndex, AnimationPath::Scale,
                    channel->mNumScalingKeys, channel->mScalingKeys,
                    [](std::vector<float>& values, const aiVectorKey& key) {
                        const Vec3 value = ConvertVector(key.mValue);
                        values.insert(values.end(), {value.x, value.y, value.z});
                    });
            }
        }

        Log::Info("Imported '" + path.string() + "': " + std::to_string(output.Meshes.size()) +
            " meshes, " + std::to_string(output.Nodes.size()) + " nodes, " +
            std::to_string(output.Animations.size()) + " animations");
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        output = {};
        return false;
    }
}

} // namespace astra
