#include "scene/Material.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include "core/FileSystem.h"
#include "core/Log.h"
#include "graphics/ResourceManager.h"

namespace astra {
namespace {

std::string Trim(std::string value) {
    const auto isSpace = [](unsigned char character) { return std::isspace(character) != 0; };
    value.erase(value.begin(), std::find_if_not(value.begin(), value.end(), isSpace));
    value.erase(std::find_if_not(value.rbegin(), value.rend(), isSpace).base(), value.end());
    return value;
}

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

template <typename T>
bool ParseScalar(const std::string& text, T& output) {
    std::istringstream stream(text);
    stream >> output;
    return stream && stream.peek() == std::char_traits<char>::eof();
}

bool ParseFloats(const std::string& text, float* output, std::size_t count) {
    std::istringstream stream(text);
    for (std::size_t index = 0; index < count; ++index) {
        if (!(stream >> output[index])) return false;
    }
    return stream.peek() == std::char_traits<char>::eof();
}

} // namespace

Material::Constants Material::MakeConstants() const {
    return {
        BaseColor,
        {Metallic, Roughness, NormalStrength, EmissiveIntensity},
        {Emission, 0.0f},
        {UvScale.x, UvScale.y, UvOffset.x, UvOffset.y},
        {AlphaCutoff, static_cast<float>(Mode), OcclusionStrength, DoubleSided ? 1.0f : 0.0f}
    };
}

std::shared_ptr<Material> MaterialSystem::Load(const std::filesystem::path& path) {
    const std::filesystem::path absolutePath = NormalizedAbsolutePath(path);
    const std::string key = PathCacheKey(path);
    if (const auto found = m_cache.find(key); found != m_cache.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }

    std::ifstream stream(absolutePath);
    if (!stream) {
        Log::Error("Cannot open material: " + path.string());
        return nullptr;
    }

    std::unordered_map<std::string, std::string> values;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(stream, line)) {
        ++lineNumber;
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) line.erase(comment);
        line = Trim(line);
        if (line.empty()) continue;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            Log::Warn("Invalid material line " + path.string() + ":" + std::to_string(lineNumber));
            continue;
        }
        values[Lower(Trim(line.substr(0, equals)))] = Trim(line.substr(equals + 1));
    }

    auto material = std::make_shared<Material>();
    const std::unordered_set<std::string> knownKeys = {
        "name", "basecolor", "metallic", "roughness", "normalstrength", "occlusionstrength",
        "emission", "emissiveintensity", "uvscale", "uvoffset", "alphamode", "alphacutoff",
        "doublesided", "albedotexture", "normaltexture", "ormtexture", "emissivetexture"
    };
    for (const auto& entry : values) {
        if (!knownKeys.count(entry.first)) {
            Log::Warn("Unknown material key '" + entry.first + "' in " + path.string());
        }
    }

    auto get = [&values](const std::string& name) -> const std::string* {
        const auto found = values.find(name);
        return found != values.end() ? &found->second : nullptr;
    };
    auto scalar = [&get](const std::string& name, float& target) {
        if (const std::string* text = get(name)) {
            if (!ParseScalar(*text, target)) Log::Warn("Invalid float for material key " + name);
        }
    };

    if (const std::string* value = get("name")) material->Name = *value;
    scalar("metallic", material->Metallic);
    scalar("roughness", material->Roughness);
    scalar("normalstrength", material->NormalStrength);
    scalar("occlusionstrength", material->OcclusionStrength);
    scalar("emissiveintensity", material->EmissiveIntensity);
    scalar("alphacutoff", material->AlphaCutoff);
    material->Metallic = Saturate(material->Metallic);
    material->Roughness = std::max(0.045f, Saturate(material->Roughness));

    if (const std::string* value = get("basecolor")) {
        float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        std::istringstream parser(*value);
        parser >> rgba[0] >> rgba[1] >> rgba[2];
        if (parser) {
            if (!(parser >> rgba[3])) rgba[3] = 1.0f;
            material->BaseColor = {rgba[0], rgba[1], rgba[2], rgba[3]};
        }
    }
    if (const std::string* value = get("emission")) {
        float rgb[3]{};
        if (ParseFloats(*value, rgb, 3)) material->Emission = {rgb[0], rgb[1], rgb[2]};
    }
    if (const std::string* value = get("uvscale")) {
        float scale[2]{1.0f, 1.0f};
        if (ParseFloats(*value, scale, 2)) material->UvScale = {scale[0], scale[1]};
    }
    if (const std::string* value = get("uvoffset")) {
        float offset[2]{};
        if (ParseFloats(*value, offset, 2)) material->UvOffset = {offset[0], offset[1]};
    }
    if (const std::string* value = get("alphamode")) {
        const std::string mode = Lower(*value);
        if (mode == "mask") material->Mode = AlphaMode::Mask;
        else if (mode == "blend") material->Mode = AlphaMode::Blend;
        else material->Mode = AlphaMode::Opaque;
    }
    if (const std::string* value = get("doublesided")) {
        const std::string flag = Lower(*value);
        material->DoubleSided = flag == "true" || flag == "1" || flag == "yes";
    }

    auto loadTexture = [&](const char* key, bool srgb,
        std::filesystem::path& sourcePath) -> std::shared_ptr<Texture> {
        const std::string* value = get(key);
        if (!value || value->empty()) return nullptr;
        std::filesystem::path texturePath = *value;
        if (texturePath.is_relative()) {
            const std::filesystem::path besideMaterial = absolutePath.parent_path() / texturePath;
            texturePath = std::filesystem::exists(besideMaterial) ? besideMaterial : LocateAsset(texturePath);
        }
        sourcePath = texturePath;
        auto texture = m_resources.LoadTexture(texturePath, srgb);
        if (!texture) Log::Warn("Material '" + material->Name + "' will use a default texture for " + key);
        return texture;
    };
    material->AlbedoTexture = loadTexture("albedotexture", true, material->AlbedoSource);
    material->NormalTexture = loadTexture("normaltexture", false, material->NormalSource);
    material->OrmTexture = loadTexture("ormtexture", false, material->OrmSource);
    material->EmissiveTexture = loadTexture("emissivetexture", true, material->EmissiveSource);

    m_cache[key] = material;
    return material;
}

} // namespace astra
