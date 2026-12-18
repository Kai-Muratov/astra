#include "scene/Model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>

#include "core/Log.h"
#include "graphics/ResourceManager.h"

#define CGLTF_IMPLEMENTATION
#include "cgltf/cgltf.h"
#include "stb/stb_image.h"

namespace astra {
namespace {

constexpr std::size_t kMaxJoints = 64;

const char* ResultString(cgltf_result result) {
    switch (result) {
    case cgltf_result_success: return "success";
    case cgltf_result_data_too_short: return "data too short";
    case cgltf_result_unknown_format: return "unknown format";
    case cgltf_result_invalid_json: return "invalid JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF";
    case cgltf_result_invalid_options: return "invalid options";
    case cgltf_result_file_not_found: return "file not found";
    case cgltf_result_io_error: return "I/O error";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "legacy glTF";
    default: return "unknown cgltf error";
    }
}

template <typename T>
int PointerIndex(const T* base, const T* pointer) {
    return pointer ? static_cast<int>(pointer - base) : -1;
}

std::vector<float> ReadFloats(const cgltf_accessor* accessor) {
    if (!accessor) return {};
    const std::size_t components = cgltf_num_components(accessor->type);
    std::vector<float> values(accessor->count * components);
    if (!values.empty() && cgltf_accessor_unpack_floats(accessor, values.data(), values.size()) != values.size()) {
        throw std::runtime_error("Could not read a glTF accessor");
    }
    return values;
}

const cgltf_accessor* FindAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type) {
    for (cgltf_size index = 0; index < primitive.attributes_count; ++index) {
        const cgltf_attribute& attribute = primitive.attributes[index];
        if (attribute.type == type && attribute.index == 0) {
            return attribute.data;
        }
    }
    return nullptr;
}

struct ImageRGBA {
    std::uint32_t Width = 0;
    std::uint32_t Height = 0;
    std::vector<std::uint8_t> Pixels;

    bool Empty() const { return Pixels.empty(); }
};

bool DecodeImage(const cgltf_image* image, const std::filesystem::path& modelDirectory, ImageRGBA& output) {
    if (!image) return false;
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = nullptr;

    if (image->buffer_view) {
        const std::uint8_t* data = cgltf_buffer_view_data(image->buffer_view);
        if (!data || image->buffer_view->size > static_cast<cgltf_size>(std::numeric_limits<int>::max())) {
            return false;
        }
        pixels = stbi_load_from_memory(data, static_cast<int>(image->buffer_view->size),
            &width, &height, &channels, 4);
    } else if (image->uri) {
        const std::string uri = image->uri;
        if (uri.rfind("data:", 0) == 0) {
            Log::Warn("Data-URI images are not supported by this lightweight loader; embed them in GLB instead");
            return false;
        }
        const std::filesystem::path path = modelDirectory / std::filesystem::path(uri);
        pixels = stbi_load(path.string().c_str(), &width, &height, &channels, 4);
        if (!pixels) {
            Log::Warn("Could not load glTF image '" + path.string() + "': " + stbi_failure_reason());
        }
    }

    if (!pixels || width <= 0 || height <= 0) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> guard(pixels, &stbi_image_free);
    output.Width = static_cast<std::uint32_t>(width);
    output.Height = static_cast<std::uint32_t>(height);
    const std::size_t byteCount = static_cast<std::size_t>(width) * height * 4;
    output.Pixels.assign(pixels, pixels + byteCount);
    return true;
}

void GenerateNormals(std::vector<Vertex>& vertices, const std::vector<std::uint32_t>& indices,
    std::size_t vertexBegin, std::size_t vertexEnd) {
    for (std::size_t index = vertexBegin; index < vertexEnd; ++index) {
        vertices[index].Normal = {};
    }
    for (std::size_t index = 0; index + 2 < indices.size(); index += 3) {
        const std::uint32_t ia = indices[index];
        const std::uint32_t ib = indices[index + 1];
        const std::uint32_t ic = indices[index + 2];
        const Vec3 normal = Cross(vertices[ib].Position - vertices[ia].Position,
            vertices[ic].Position - vertices[ia].Position);
        vertices[ia].Normal += normal;
        vertices[ib].Normal += normal;
        vertices[ic].Normal += normal;
    }
    for (std::size_t index = vertexBegin; index < vertexEnd; ++index) {
        vertices[index].Normal = Normalize(vertices[index].Normal);
        if (LengthSquared(vertices[index].Normal) < kEpsilon) {
            vertices[index].Normal = {0.0f, 1.0f, 0.0f};
        }
    }
}

void GenerateTangents(std::vector<Vertex>& vertices, const std::vector<std::uint32_t>& indices,
    std::size_t vertexBegin, std::size_t vertexEnd) {
    std::vector<Vec3> bitangents(vertices.size());
    for (std::size_t index = vertexBegin; index < vertexEnd; ++index) {
        vertices[index].Tangent = {0.0f, 0.0f, 0.0f, 1.0f};
    }

    for (std::size_t index = 0; index + 2 < indices.size(); index += 3) {
        const std::uint32_t ia = indices[index];
        const std::uint32_t ib = indices[index + 1];
        const std::uint32_t ic = indices[index + 2];
        const Vec3 edge1 = vertices[ib].Position - vertices[ia].Position;
        const Vec3 edge2 = vertices[ic].Position - vertices[ia].Position;
        const Vec2 uv1 = vertices[ib].Uv - vertices[ia].Uv;
        const Vec2 uv2 = vertices[ic].Uv - vertices[ia].Uv;
        const float determinant = uv1.x * uv2.y - uv1.y * uv2.x;
        if (std::fabs(determinant) < kEpsilon) continue;
        const float reciprocal = 1.0f / determinant;
        const Vec3 tangent = (edge1 * uv2.y - edge2 * uv1.y) * reciprocal;
        const Vec3 bitangent = (edge2 * uv1.x - edge1 * uv2.x) * reciprocal;
        for (std::uint32_t vertexIndex : {ia, ib, ic}) {
            vertices[vertexIndex].Tangent.x += tangent.x;
            vertices[vertexIndex].Tangent.y += tangent.y;
            vertices[vertexIndex].Tangent.z += tangent.z;
            bitangents[vertexIndex] += bitangent;
        }
    }

    for (std::size_t index = vertexBegin; index < vertexEnd; ++index) {
        Vertex& vertex = vertices[index];
        const Vec3 normal = vertex.Normal;
        Vec3 tangent{vertex.Tangent.x, vertex.Tangent.y, vertex.Tangent.z};
        tangent = tangent - normal * Dot(normal, tangent);
        if (LengthSquared(tangent) < kEpsilon) {
            const Vec3 axis = std::fabs(normal.y) < 0.99f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
            tangent = Cross(axis, normal);
        }
        tangent = Normalize(tangent);
        vertex.Tangent = {tangent, Dot(Cross(normal, tangent), bitangents[index]) < 0.0f ? -1.0f : 1.0f};
    }
}

} // namespace

ModelLoader::ModelLoader(ResourceManager& resources)
    : m_resources(resources), m_defaultMaterial(std::make_shared<Material>()) {
    m_defaultMaterial->Name = "glTF default";
}

std::shared_ptr<Model> ModelLoader::Load(const std::filesystem::path& path) {
    const std::string cacheKey = std::filesystem::absolute(path).lexically_normal().string();
    if (const auto found = m_cache.find(cacheKey); found != m_cache.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }

    try {
        cgltf_options options{};
        cgltf_data* rawData = nullptr;
        const std::string nativePath = path.string();
        cgltf_result result = cgltf_parse_file(&options, nativePath.c_str(), &rawData);
        std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(rawData, &cgltf_free);
        if (result != cgltf_result_success) {
            throw std::runtime_error(ResultString(result));
        }
        result = cgltf_load_buffers(&options, data.get(), nativePath.c_str());
        if (result != cgltf_result_success) {
            throw std::runtime_error(std::string("buffer loading: ") + ResultString(result));
        }
        result = cgltf_validate(data.get());
        if (result != cgltf_result_success) {
            throw std::runtime_error(std::string("validation: ") + ResultString(result));
        }

        auto model = std::make_shared<Model>();
        const std::filesystem::path modelDirectory = path.parent_path();

        model->Nodes.resize(data->nodes_count);
        for (cgltf_size index = 0; index < data->nodes_count; ++index) {
            const cgltf_node& source = data->nodes[index];
            ModelNode& target = model->Nodes[index];
            target.Name = source.name ? source.name : "Node" + std::to_string(index);
            target.Parent = PointerIndex(data->nodes, source.parent);
            target.Mesh = PointerIndex(data->meshes, source.mesh);
            target.Skin = PointerIndex(data->skins, source.skin);
            if (source.has_matrix) {
                Mat4 matrix;
                for (std::size_t row = 0; row < 4; ++row) {
                    for (std::size_t column = 0; column < 4; ++column) {
                        // glTF stores column-major floats; Astra stores row-major.
                        matrix.At(row, column) = source.matrix[column * 4 + row];
                    }
                }
                DecomposeTRS(matrix, target.Translation, target.Rotation, target.Scale);
            } else {
                if (source.has_translation) target.Translation = {source.translation[0], source.translation[1], source.translation[2]};
                if (source.has_rotation) target.Rotation = Normalize({source.rotation[0], source.rotation[1], source.rotation[2], source.rotation[3]});
                if (source.has_scale) target.Scale = {source.scale[0], source.scale[1], source.scale[2]};
            }
            for (cgltf_size child = 0; child < source.children_count; ++child) {
                target.Children.push_back(PointerIndex(data->nodes, source.children[child]));
            }
        }

        model->Skins.resize(data->skins_count);
        for (cgltf_size skinIndex = 0; skinIndex < data->skins_count; ++skinIndex) {
            const cgltf_skin& source = data->skins[skinIndex];
            if (source.joints_count > kMaxJoints) {
                throw std::runtime_error("Skin exceeds the 64-joint shader palette limit");
            }
            ModelSkin& target = model->Skins[skinIndex];
            target.Joints.reserve(source.joints_count);
            for (cgltf_size joint = 0; joint < source.joints_count; ++joint) {
                target.Joints.push_back(PointerIndex(data->nodes, source.joints[joint]));
            }
            target.InverseBindMatrices.resize(source.joints_count);
            if (source.inverse_bind_matrices) {
                const std::vector<float> matrices = ReadFloats(source.inverse_bind_matrices);
                if (matrices.size() != source.joints_count * 16) {
                    throw std::runtime_error("Invalid inverse bind matrix accessor");
                }
                for (cgltf_size joint = 0; joint < source.joints_count; ++joint) {
                    for (std::size_t row = 0; row < 4; ++row) {
                        for (std::size_t column = 0; column < 4; ++column) {
                            target.InverseBindMatrices[joint].At(row, column) = matrices[joint * 16 + column * 4 + row];
                        }
                    }
                }
            }
        }

        auto loadImageTexture = [&](const cgltf_texture_view& view, bool srgb) -> std::shared_ptr<Texture> {
            if (!view.texture || !view.texture->image) return nullptr;
            const cgltf_image* image = view.texture->image;
            ImageRGBA decoded;
            if (!DecodeImage(image, modelDirectory, decoded)) return nullptr;
            const std::string key = cacheKey + "#image" + std::to_string(cgltf_image_index(data.get(), image));
            return m_resources.CreateRGBATexture(key, decoded.Width, decoded.Height,
                decoded.Pixels.data(), srgb, true);
        };

        auto packORM = [&](const cgltf_material& source, std::size_t materialIndex) -> std::shared_ptr<Texture> {
            const cgltf_texture* metallicRoughness = source.pbr_metallic_roughness.metallic_roughness_texture.texture;
            const cgltf_texture* occlusion = source.occlusion_texture.texture;
            if (!metallicRoughness && !occlusion) return nullptr;

            ImageRGBA mrImage;
            ImageRGBA aoImage;
            if (metallicRoughness) DecodeImage(metallicRoughness->image, modelDirectory, mrImage);
            if (occlusion) DecodeImage(occlusion->image, modelDirectory, aoImage);
            const ImageRGBA* sizeSource = !mrImage.Empty() ? &mrImage : &aoImage;
            if (!sizeSource || sizeSource->Empty()) return nullptr;
            const std::uint32_t width = sizeSource->Width;
            const std::uint32_t height = sizeSource->Height;
            std::vector<std::uint8_t> packed(static_cast<std::size_t>(width) * height * 4, 255);

            auto sample = [](const ImageRGBA& image, std::uint32_t x, std::uint32_t y,
                std::uint32_t width, std::uint32_t height, std::size_t channel, std::uint8_t fallback) {
                if (image.Empty()) return fallback;
                const std::uint32_t sourceX = std::min(image.Width - 1,
                    static_cast<std::uint32_t>((static_cast<std::uint64_t>(x) * image.Width) / width));
                const std::uint32_t sourceY = std::min(image.Height - 1,
                    static_cast<std::uint32_t>((static_cast<std::uint64_t>(y) * image.Height) / height));
                return image.Pixels[(static_cast<std::size_t>(sourceY) * image.Width + sourceX) * 4 + channel];
            };

            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::size_t destination = (static_cast<std::size_t>(y) * width + x) * 4;
                    packed[destination] = sample(aoImage, x, y, width, height, 0, 255);
                    packed[destination + 1] = sample(mrImage, x, y, width, height, 1, 255);
                    packed[destination + 2] = sample(mrImage, x, y, width, height, 2, 255);
                    packed[destination + 3] = 255;
                }
            }
            return m_resources.CreateRGBATexture(cacheKey + "#material" + std::to_string(materialIndex) + "#orm",
                width, height, packed.data(), false, true);
        };

        model->Materials.resize(data->materials_count);
        for (cgltf_size materialIndex = 0; materialIndex < data->materials_count; ++materialIndex) {
            const cgltf_material& source = data->materials[materialIndex];
            auto material = std::make_shared<Material>();
            material->Name = source.name ? source.name : "Material" + std::to_string(materialIndex);
            if (source.has_pbr_metallic_roughness) {
                const auto& pbr = source.pbr_metallic_roughness;
                material->BaseColor = {pbr.base_color_factor[0], pbr.base_color_factor[1],
                    pbr.base_color_factor[2], pbr.base_color_factor[3]};
                material->Metallic = pbr.metallic_factor;
                material->Roughness = pbr.roughness_factor;
                material->AlbedoTexture = loadImageTexture(pbr.base_color_texture, true);
                if (pbr.base_color_texture.has_transform) {
                    const auto& transform = pbr.base_color_texture.transform;
                    material->UvOffset = {transform.offset[0], transform.offset[1]};
                    material->UvScale = {transform.scale[0], transform.scale[1]};
                    if (std::fabs(transform.rotation) > kEpsilon) {
                        Log::Warn("UV rotation is ignored for material " + material->Name);
                    }
                }
            }
            material->NormalStrength = source.normal_texture.scale;
            material->OcclusionStrength = source.occlusion_texture.scale;
            material->NormalTexture = loadImageTexture(source.normal_texture, false);
            material->OrmTexture = packORM(source, materialIndex);
            material->EmissiveTexture = loadImageTexture(source.emissive_texture, true);
            material->Emission = {source.emissive_factor[0], source.emissive_factor[1], source.emissive_factor[2]};
            material->EmissiveIntensity = source.has_emissive_strength ? source.emissive_strength.emissive_strength : 1.0f;
            material->AlphaCutoff = source.alpha_cutoff;
            material->DoubleSided = source.double_sided != 0;
            if (source.alpha_mode == cgltf_alpha_mode_mask) material->Mode = AlphaMode::Mask;
            else if (source.alpha_mode == cgltf_alpha_mode_blend) material->Mode = AlphaMode::Blend;
            if (source.unlit) Log::Warn("KHR_materials_unlit is approximated with the standard PBR shader: " + material->Name);
            model->Materials[materialIndex] = material;
        }

        int defaultMaterialIndex = -1;
        auto getDefaultMaterialIndex = [&]() {
            if (defaultMaterialIndex < 0) {
                defaultMaterialIndex = static_cast<int>(model->Materials.size());
                model->Materials.push_back(m_defaultMaterial);
            }
            return static_cast<std::uint32_t>(defaultMaterialIndex);
        };

        model->Meshes.resize(data->meshes_count);
        for (cgltf_size meshIndex = 0; meshIndex < data->meshes_count; ++meshIndex) {
            const cgltf_mesh& sourceMesh = data->meshes[meshIndex];
            MeshData meshData;
            bool hasSkinning = false;
            for (cgltf_size primitiveIndex = 0; primitiveIndex < sourceMesh.primitives_count; ++primitiveIndex) {
                const cgltf_primitive& source = sourceMesh.primitives[primitiveIndex];
                if (source.targets_count > 0) {
                    Log::Warn("Morph targets are not applied in mesh " + std::to_string(meshIndex));
                }
                if (source.type != cgltf_primitive_type_triangles) {
                    Log::Warn("Only triangle primitives are supported; skipping a primitive");
                    continue;
                }
                const cgltf_accessor* positions = FindAttribute(source, cgltf_attribute_type_position);
                if (!positions || positions->count == 0) continue;

                const std::size_t vertexBegin = meshData.Vertices.size();
                const std::size_t vertexCount = positions->count;
                meshData.Vertices.resize(vertexBegin + vertexCount);
                const std::vector<float> positionValues = ReadFloats(positions);
                for (std::size_t vertex = 0; vertex < vertexCount; ++vertex) {
                    Vertex& target = meshData.Vertices[vertexBegin + vertex];
                    target.Position = {positionValues[vertex * 3], positionValues[vertex * 3 + 1], positionValues[vertex * 3 + 2]};
                }

                auto readVector = [&](cgltf_attribute_type type, auto&& writer) {
                    const cgltf_accessor* accessor = FindAttribute(source, type);
                    if (!accessor) return false;
                    const std::vector<float> values = ReadFloats(accessor);
                    const std::size_t components = cgltf_num_components(accessor->type);
                    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex) {
                        writer(meshData.Vertices[vertexBegin + vertex], values.data() + vertex * components, components);
                    }
                    return true;
                };

                const bool hasNormals = readVector(cgltf_attribute_type_normal,
                    [](Vertex& vertex, const float* values, std::size_t) {
                        vertex.Normal = {values[0], values[1], values[2]};
                    });
                readVector(cgltf_attribute_type_tangent,
                    [](Vertex& vertex, const float* values, std::size_t components) {
                        vertex.Tangent = {values[0], values[1], values[2], components >= 4 ? values[3] : 1.0f};
                    });
                readVector(cgltf_attribute_type_texcoord,
                    [](Vertex& vertex, const float* values, std::size_t) {
                        vertex.Uv = {values[0], values[1]};
                    });
                readVector(cgltf_attribute_type_color,
                    [](Vertex& vertex, const float* values, std::size_t components) {
                        vertex.Color = {values[0], values[1], values[2], components >= 4 ? values[3] : 1.0f};
                    });

                const cgltf_accessor* joints = FindAttribute(source, cgltf_attribute_type_joints);
                const cgltf_accessor* weights = FindAttribute(source, cgltf_attribute_type_weights);
                if (joints && weights) {
                    hasSkinning = true;
                    const std::vector<float> weightValues = ReadFloats(weights);
                    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex) {
                        Vertex& target = meshData.Vertices[vertexBegin + vertex];
                        cgltf_uint jointValues[4]{};
                        if (!cgltf_accessor_read_uint(joints, vertex, jointValues, 4)) {
                            throw std::runtime_error("Could not read JOINTS_0");
                        }
                        for (std::size_t component = 0; component < 4; ++component) {
                            target.Joints[component] = static_cast<std::uint16_t>(std::min<cgltf_uint>(jointValues[component], 65535));
                        }
                        target.Weights = {weightValues[vertex * 4], weightValues[vertex * 4 + 1],
                            weightValues[vertex * 4 + 2], weightValues[vertex * 4 + 3]};
                        const float sum = target.Weights.x + target.Weights.y + target.Weights.z + target.Weights.w;
                        if (sum > kEpsilon) {
                            target.Weights.x /= sum; target.Weights.y /= sum;
                            target.Weights.z /= sum; target.Weights.w /= sum;
                        } else {
                            target.Weights = {1.0f, 0.0f, 0.0f, 0.0f};
                        }
                    }
                }

                PrimitiveData primitive;
                primitive.MaterialIndex = source.material
                    ? PointerIndex(data->materials, source.material)
                    : static_cast<int>(getDefaultMaterialIndex());
                if (source.material && !model->Materials[primitive.MaterialIndex]) {
                    model->Materials[primitive.MaterialIndex] = m_defaultMaterial;
                }
                const std::size_t indexCount = source.indices ? source.indices->count : vertexCount;
                primitive.Indices.reserve(indexCount);
                for (std::size_t index = 0; index < indexCount; ++index) {
                    const std::size_t localIndex = source.indices
                        ? cgltf_accessor_read_index(source.indices, index)
                        : index;
                    if (localIndex >= vertexCount) {
                        throw std::runtime_error("glTF primitive index is out of range");
                    }
                    primitive.Indices.push_back(static_cast<std::uint32_t>(vertexBegin + localIndex));
                }

                if (!hasNormals) GenerateNormals(meshData.Vertices, primitive.Indices, vertexBegin, meshData.Vertices.size());
                if (!FindAttribute(source, cgltf_attribute_type_tangent)) {
                    GenerateTangents(meshData.Vertices, primitive.Indices, vertexBegin, meshData.Vertices.size());
                }
                meshData.Primitives.push_back(std::move(primitive));
            }

            if (meshData.Primitives.empty()) {
                throw std::runtime_error("Mesh " + std::to_string(meshIndex) + " has no supported primitives");
            }
            model->Meshes[meshIndex].Gpu = m_resources.CreateMesh(cacheKey + "#mesh" + std::to_string(meshIndex), meshData);
            model->Meshes[meshIndex].HasSkinning = hasSkinning;
        }

        model->Animations.resize(data->animations_count);
        for (cgltf_size animationIndex = 0; animationIndex < data->animations_count; ++animationIndex) {
            const cgltf_animation& source = data->animations[animationIndex];
            AnimationClip& target = model->Animations[animationIndex];
            target.Name = source.name ? source.name : "Animation" + std::to_string(animationIndex);
            for (cgltf_size channelIndex = 0; channelIndex < source.channels_count; ++channelIndex) {
                const cgltf_animation_channel& channel = source.channels[channelIndex];
                if (channel.target_path == cgltf_animation_path_type_weights) {
                    Log::Warn("Morph-weight animation is skipped in " + target.Name);
                    continue;
                }
                if (!channel.target_node || !channel.sampler || !channel.sampler->input || !channel.sampler->output) {
                    continue;
                }

                AnimationChannel output;
                output.NodeIndex = PointerIndex(data->nodes, channel.target_node);
                if (channel.target_path == cgltf_animation_path_type_rotation) output.Path = AnimationPath::Rotation;
                else if (channel.target_path == cgltf_animation_path_type_scale) output.Path = AnimationPath::Scale;
                else output.Path = AnimationPath::Translation;
                if (channel.sampler->interpolation == cgltf_interpolation_type_step) {
                    output.Interpolation = AnimationInterpolation::Step;
                } else if (channel.sampler->interpolation == cgltf_interpolation_type_cubic_spline) {
                    output.Interpolation = AnimationInterpolation::CubicSpline;
                }
                output.Times = ReadFloats(channel.sampler->input);
                output.Values = ReadFloats(channel.sampler->output);
                const std::size_t components = output.ComponentCount();
                const std::size_t stride = components * (output.Interpolation == AnimationInterpolation::CubicSpline ? 3u : 1u);
                if (output.Times.empty() || output.Values.size() != output.Times.size() * stride) {
                    throw std::runtime_error("Invalid animation sampler in " + target.Name);
                }
                target.Duration = std::max(target.Duration, output.Times.back());
                target.Channels.push_back(std::move(output));
            }
        }

        m_cache[cacheKey] = model;
        Log::Info("Loaded glTF '" + path.string() + "': " + std::to_string(model->Nodes.size()) +
            " nodes, " + std::to_string(model->Meshes.size()) + " meshes, " +
            std::to_string(model->Animations.size()) + " animations");
        return model;
    } catch (const std::exception& exception) {
        Log::Error("Could not load glTF '" + path.string() + "': " + exception.what());
        return nullptr;
    }
}

} // namespace astra
