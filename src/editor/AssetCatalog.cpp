#include "editor/AssetCatalog.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace astra {
namespace {

std::string LowerString(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

std::string LowerExtension(const std::filesystem::path& path) {
    return LowerString(path.extension().string());
}

bool LowerLess(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
        [](unsigned char left, unsigned char right) {
            return std::tolower(left) < std::tolower(right);
        });
}

} // namespace

AssetKind AssetCatalog::Classify(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    if (extension == ".obj" || extension == ".fbx" || extension == ".gltf" || extension == ".glb") {
        return AssetKind::Model;
    }
    if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
        extension == ".bmp" || extension == ".tga" || extension == ".dds") {
        return AssetKind::Image;
    }
    if (extension == ".astscene") return AssetKind::Scene;
    if (extension == ".lua") return AssetKind::Script;
    if (extension == ".material" || extension == ".mtl") return AssetKind::Material;
    if (extension == ".wav" || extension == ".mp3" || extension == ".ogg") return AssetKind::Audio;
    return AssetKind::File;
}

bool AssetCatalog::IsAnimationCandidate(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".fbx" || extension == ".gltf" || extension == ".glb";
}

bool AssetCatalog::IsPreviewable(AssetKind kind, const std::filesystem::path& path) {
    if (kind == AssetKind::Material) {
        // Wavefront .mtl files are OBJ dependencies, not Astra's key=value
        // material format. Do not route them through MaterialSystem::Load.
        return LowerExtension(path) == ".material";
    }
    return kind == AssetKind::Model || kind == AssetKind::Image || kind == AssetKind::Audio;
}

std::string AssetCatalog::KindName(AssetKind kind) {
    switch (kind) {
    case AssetKind::Directory: return "Folder";
    case AssetKind::Model: return "Model";
    case AssetKind::Image: return "Image";
    case AssetKind::Scene: return "Scene";
    case AssetKind::Script: return "Script";
    case AssetKind::Material: return "Material";
    case AssetKind::Audio: return "Audio";
    case AssetKind::File:
    default: return "File";
    }
}

bool AssetCatalog::SetRoot(const std::filesystem::path& root, std::string& error) {
    error.clear();
    std::error_code code;
    const std::filesystem::path absolute = std::filesystem::absolute(root, code).lexically_normal();
    if (code || !std::filesystem::is_directory(absolute, code) || code) {
        error = "Asset root is not a readable directory: " + root.string();
        return false;
    }
    m_root = absolute;
    Refresh();
    error = m_lastError;
    return m_lastError.empty();
}

void AssetCatalog::Refresh() {
    m_entries.clear();
    m_lastError.clear();
    if (m_root.empty()) {
        m_lastError = "Asset root is not set";
        return;
    }

    std::error_code code;
    std::filesystem::recursive_directory_iterator iterator(m_root,
        std::filesystem::directory_options::skip_permission_denied, code);
    const std::filesystem::recursive_directory_iterator end;
    if (code) {
        m_lastError = "Could not scan asset root: " + code.message();
        return;
    }
    constexpr std::size_t kMaxEntries = 20000;
    while (iterator != end && m_entries.size() < kMaxEntries) {
        const std::filesystem::directory_entry entry = *iterator;
        std::error_code typeCode;
        const bool directory = entry.is_directory(typeCode);
        if (typeCode) {
            iterator.increment(code);
            if (code) break;
            continue;
        }
        if (directory) {
            const std::string name = LowerString(entry.path().filename().string());
            const bool hidden = !name.empty() && name.front() == '.';
            const bool dependency = name == "third_party" || name == "node_modules" ||
                name == "dist" || name == "out" || name == "build" ||
                name.rfind("build-", 0) == 0 || name.rfind("cmake-build-", 0) == 0;
            if (hidden || dependency) {
                iterator.disable_recursion_pending();
                iterator.increment(code);
                if (code) break;
                continue;
            }
        }
        const std::filesystem::path relative = std::filesystem::relative(entry.path(), m_root, code);
        if (code) {
            code.clear();
            iterator.increment(code);
            continue;
        }
        AssetEntry item;
        item.FullPath = entry.path().lexically_normal();
        item.RelativePath = relative.generic_string();
        item.Directory = directory;
        item.Kind = directory ? AssetKind::Directory : Classify(entry.path());
        if (!directory) {
            const std::uintmax_t size = entry.file_size(typeCode);
            if (!typeCode) item.Size = static_cast<std::uint64_t>(size);
        }
        m_entries.push_back(std::move(item));

        iterator.increment(code);
        if (code) {
            m_lastError = "Asset scan stopped early: " + code.message();
            code.clear();
            break;
        }
    }
    if (iterator != end && m_entries.size() >= kMaxEntries) {
        m_lastError = "Asset scan reached the 20000-entry safety limit";
    }
    std::sort(m_entries.begin(), m_entries.end(), [](const AssetEntry& a, const AssetEntry& b) {
        if (a.Directory != b.Directory) return a.Directory > b.Directory;
        return LowerLess(a.RelativePath, b.RelativePath);
    });
}

} // namespace astra
