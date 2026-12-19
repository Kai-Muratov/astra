#include "scene/ModelDependencyValidator.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "scene/AssetImport.h"

#define CGLTF_IMPLEMENTATION
#include "cgltf/cgltf.h"

namespace astra {
namespace {

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

std::string Extension(const std::filesystem::path& path) {
    return Lower(path.extension().string());
}

std::vector<std::string> Tokens(const std::string& text) {
    std::vector<std::string> result;
    std::string current;
    bool quoted = false;
    for (char character : text) {
        if (character == '"') {
            quoted = !quoted;
        } else if (std::isspace(static_cast<unsigned char>(character)) && !quoted) {
            if (!current.empty()) {
                result.push_back(std::move(current));
                current.clear();
            }
        } else {
            current.push_back(character);
        }
    }
    if (!current.empty()) result.push_back(std::move(current));
    return result;
}

std::string WithoutComment(std::string line) {
    bool quoted = false;
    for (std::size_t index = 0; index < line.size(); ++index) {
        if (line[index] == '"') quoted = !quoted;
        if (line[index] == '#' && !quoted) {
            line.erase(index);
            break;
        }
    }
    return line;
}

std::filesystem::path ResolveReference(const std::filesystem::path& base,
    const std::string& reference) {
    std::string native = reference;
    std::replace(native.begin(), native.end(), '\\', '/');
    const std::filesystem::path path(native);
    return (path.is_absolute() ? path : base / path).lexically_normal();
}

void RequireFile(const std::filesystem::path& path, const std::filesystem::path& model) {
    std::error_code code;
    const bool exists = std::filesystem::is_regular_file(path, code);
    if (code || !exists) {
        throw std::runtime_error("Model dependency referenced by '" + model.string() +
            "' is missing: " + path.string());
    }
}

bool EscapesDirectory(const std::filesystem::path& relative) {
    const std::string text = relative.lexically_normal().generic_string();
    return relative.is_absolute() || text == ".." || text.rfind("../", 0) == 0;
}

void RequirePortableReference(const std::filesystem::path& model,
    const std::filesystem::path& modelDirectory, const std::string& reference,
    const std::filesystem::path& resolved) {
    std::string native = reference;
    std::replace(native.begin(), native.end(), '\\', '/');
    const std::filesystem::path original(native);
    const std::filesystem::path relative = resolved.lexically_relative(modelDirectory);
    // std::filesystem uses host rules. Recognize a Windows drive explicitly so
    // portable validation does not accept C:/... when tests run on POSIX.
    const std::string portable = original.generic_string();
    const bool windowsDrive = portable.size() >= 2 &&
        std::isalpha(static_cast<unsigned char>(portable[0])) && portable[1] == ':';
    if (original.is_absolute() || original.has_root_name() || original.has_root_directory() ||
        windowsDrive || relative.empty() || EscapesDirectory(relative)) {
        throw std::runtime_error("Model dependency referenced by '" + model.string() +
            "' must stay relative to the model directory so export can preserve it: " + reference);
    }
    RequireFile(resolved, model);
    // The exporter copies regular files, not links, and its recursive scan does
    // not follow directory symlinks. Reject every link below the model directory
    // rather than allowing a valid-looking source to produce an incomplete game.
    std::filesystem::path current = modelDirectory;
    for (const auto& component : relative) {
        current /= component;
        std::error_code code;
        const bool symbolicLink = std::filesystem::is_symlink(current, code);
        if (code) {
            throw std::runtime_error("Could not inspect model dependency '" + current.string() +
                "': " + code.message());
        }
        if (symbolicLink) {
            throw std::runtime_error("Model dependency referenced by '" + model.string() +
                "' must not traverse a symbolic link so export can preserve it: " + reference);
        }
    }
}

bool IsTextureDirective(const std::string& directive) {
    static const std::unordered_set<std::string> directives = {
        "bump", "map_bump", "disp", "map_disp", "decal", "map_decal", "refl",
        "map_ka", "map_kd", "map_ks", "map_ns", "map_d", "map_pm", "map_pr",
        "map_occ", "map_ao", "map_metal", "map_metalness", "map_rough",
        "map_roughness", "map_normal", "map_emissive", "map_emission"
    };
    return directives.find(directive) != directives.end();
}

void ValidateMtl(const std::filesystem::path& path, const std::filesystem::path& model,
    const std::filesystem::path& modelDirectory, std::unordered_set<std::string>& visited) {
    const std::string key = path.lexically_normal().generic_string();
    if (!visited.insert(key).second) return;
    RequireFile(path, model);
    std::ifstream stream(path);
    if (!stream) throw std::runtime_error("Could not read model dependency: " + path.string());
    std::string line;
    while (std::getline(stream, line)) {
        const std::vector<std::string> tokens = Tokens(WithoutComment(line));
        if (tokens.size() < 2 || !IsTextureDirective(Lower(tokens.front()))) continue;
        // MTL options precede the filename. The final token is the path for
        // the map forms supported by Astra/Assimp; quoted paths retain spaces.
        RequirePortableReference(model, modelDirectory, tokens.back(),
            ResolveReference(modelDirectory, tokens.back()));
    }
}

void ValidateObj(const std::filesystem::path& model) {
    std::ifstream stream(model);
    if (!stream) throw std::runtime_error("Could not read model: " + model.string());
    const std::filesystem::path modelDirectory = model.parent_path();
    std::unordered_set<std::string> visited;
    std::string line;
    while (std::getline(stream, line)) {
        const std::vector<std::string> tokens = Tokens(WithoutComment(line));
        if (tokens.size() < 2 || Lower(tokens.front()) != "mtllib") continue;
        for (std::size_t index = 1; index < tokens.size(); ++index) {
            const std::filesystem::path material = ResolveReference(modelDirectory, tokens[index]);
            RequirePortableReference(model, modelDirectory, tokens[index], material);
            ValidateMtl(material, model, modelDirectory, visited);
        }
    }
}

bool HasFbxSignature(const std::filesystem::path& model) {
    std::ifstream stream(model, std::ios::binary);
    char bytes[256]{};
    stream.read(bytes, sizeof(bytes));
    const std::string prefix(bytes, static_cast<std::size_t>(stream.gcount()));
    return prefix.rfind("Kaydara FBX Binary", 0) == 0 ||
        prefix.rfind("; FBX", 0) == 0 ||
        prefix.find("FBXHeaderExtension") != std::string::npos;
}

void ValidateFbx(const std::filesystem::path& model) {
    // Portable exporter fixtures intentionally use opaque bytes to test copy
    // logic. Do not mistake those bytes for a parsed FBX or emit importer
    // errors for them; real FBX files are checked through the same importer
    // used by ModelLoader.
    if (!HasFbxSignature(model)) return;
    ImportedAsset imported;
    std::string error;
    if (!AssetImporter{}.Load(model, imported, error)) {
        throw std::runtime_error("Could not parse FBX model '" + model.string() +
            "' during export validation: " + error);
    }
    for (const ImportedMaterial& material : imported.Materials) {
        const ImportedTexture* textures[] = {
            &material.Albedo, &material.Normal, &material.MetallicMap,
            &material.RoughnessMap, &material.OcclusionMap,
            &material.EmissiveMap, &material.OpacityMap
        };
        for (const ImportedTexture* texture : textures) {
            if (!texture || texture->Path.empty()) continue;
            const std::string reference = texture->Reference.empty()
                ? texture->Path.generic_string() : texture->Reference;
            RequirePortableReference(model, model.parent_path(), reference, texture->Path);
        }
    }
}

std::string DecodeUri(const char* uri) {
    std::string result(uri ? uri : "");
    if (result.empty()) return result;
    // cgltf_decode_uri is the same percent-decoding used for external glTF
    // buffers. It writes a terminated string in place.
    cgltf_decode_uri(result.data());
    result.resize(std::strlen(result.c_str()));
    return result;
}

bool IsDataUri(const char* uri) {
    return uri && std::strncmp(uri, "data:", 5) == 0;
}

void ValidateGltf(const std::filesystem::path& model) {
    cgltf_options options{};
    cgltf_data* raw = nullptr;
    const std::string nativePath = model.string();
    const cgltf_result parseResult = cgltf_parse_file(&options, nativePath.c_str(), &raw);
    if (parseResult != cgltf_result_success) {
        if (raw) cgltf_free(raw);
        throw std::runtime_error("Could not parse glTF model '" + model.string() +
            "' during export validation (cgltf error " +
            std::to_string(static_cast<int>(parseResult)) + ")");
    }
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(raw, &cgltf_free);
    for (cgltf_size index = 0; index < data->buffers_count; ++index) {
        const cgltf_buffer& buffer = data->buffers[index];
        if (!buffer.uri || IsDataUri(buffer.uri)) continue;
        RequirePortableReference(model, model.parent_path(), buffer.uri,
            ResolveReference(model.parent_path(), DecodeUri(buffer.uri)));
    }
    const cgltf_result bufferResult = cgltf_load_buffers(&options, data.get(), nativePath.c_str());
    if (bufferResult != cgltf_result_success) {
        throw std::runtime_error("Could not load an external glTF buffer referenced by '" +
            model.string() + "' (cgltf error " + std::to_string(static_cast<int>(bufferResult)) + ")");
    }
    for (cgltf_size index = 0; index < data->images_count; ++index) {
        const cgltf_image& image = data->images[index];
        if (!image.uri) continue;
        if (IsDataUri(image.uri)) {
            throw std::runtime_error("glTF data-URI image in '" + model.string() +
                "' is unsupported by Astra's runtime loader; embed the image in a GLB buffer view instead");
        }
        RequirePortableReference(model, model.parent_path(), image.uri,
            ResolveReference(model.parent_path(), DecodeUri(image.uri)));
    }
}

} // namespace

void ValidateModelDependencies(const std::filesystem::path& model) {
    const std::string extension = Extension(model);
    if (extension == ".obj") ValidateObj(model);
    else if (extension == ".fbx") ValidateFbx(model);
    else if (extension == ".gltf" || extension == ".glb") ValidateGltf(model);
}

} // namespace astra
