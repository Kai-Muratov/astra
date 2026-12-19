#include "core/FileSystem.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#ifndef ASTRA_SOURCE_DIR
#define ASTRA_SOURCE_DIR "."
#endif

namespace astra {

std::filesystem::path NormalizedAbsolutePath(const std::filesystem::path& path) {
    return std::filesystem::absolute(path).lexically_normal();
}

std::string PathCacheKey(const std::filesystem::path& path) {
    return NormalizedAbsolutePath(path).generic_string();
}

std::string FormatByteSize(std::uint64_t bytes) {
    char text[64]{};
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = kKiB * 1024.0;
    constexpr double kGiB = kMiB * 1024.0;
    constexpr double kTiB = kGiB * 1024.0;
    if (bytes >= static_cast<std::uint64_t>(kTiB)) {
        std::snprintf(text, sizeof(text), "%.1f TiB", static_cast<double>(bytes) / kTiB);
    } else if (bytes >= static_cast<std::uint64_t>(kGiB)) {
        std::snprintf(text, sizeof(text), "%.1f GiB", static_cast<double>(bytes) / kGiB);
    } else if (bytes >= static_cast<std::uint64_t>(kMiB)) {
        std::snprintf(text, sizeof(text), "%.1f MiB", static_cast<double>(bytes) / kMiB);
    } else if (bytes >= static_cast<std::uint64_t>(kKiB)) {
        std::snprintf(text, sizeof(text), "%.1f KiB", static_cast<double>(bytes) / kKiB);
    } else {
        std::snprintf(text, sizeof(text), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return text;
}

namespace {
std::filesystem::path g_assetRootOverride;

bool IsWithinRoot(const std::filesystem::path& root, const std::filesystem::path& path) {
    const std::filesystem::path relative = path.lexically_relative(root);
    if (relative.empty() || relative.is_absolute()) return false;
    const std::string text = relative.generic_string();
    return text != ".." && text.rfind("../", 0) != 0;
}

std::filesystem::path IsolatedCandidate(const std::filesystem::path& path) {
    const std::filesystem::path root = NormalizedAbsolutePath(g_assetRootOverride);
    const std::filesystem::path candidate = path.is_absolute()
        ? path.lexically_normal() : (root / path).lexically_normal();
    if (!IsWithinRoot(root, candidate)) {
        throw std::runtime_error("Game asset path escapes the deployed root: " + path.string());
    }
    // Lexical containment is insufficient when a deployed subdirectory is a
    // symlink. Resolve the existing prefix (weakly_canonical also handles a
    // missing final asset) and enforce the same boundary on the real target.
    std::error_code code;
    const std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(root, code);
    if (code) {
        throw std::runtime_error("Could not resolve the deployed asset root '" +
            root.string() + "': " + code.message());
    }
    code.clear();
    const std::filesystem::path canonicalCandidate = std::filesystem::weakly_canonical(candidate, code);
    if (code) {
        throw std::runtime_error("Could not resolve game asset path '" + candidate.string() +
            "': " + code.message());
    }
    if (!IsWithinRoot(canonicalRoot, canonicalCandidate)) {
        throw std::runtime_error("Game asset path escapes the deployed root through a symbolic link: " +
            path.string());
    }
    return candidate;
}
}

std::filesystem::path ExecutableDirectory() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        buffer.resize(length);
        return std::filesystem::path(buffer).parent_path();
    }
#endif
    return std::filesystem::current_path();
}

void SetAssetRootOverride(const std::filesystem::path& root) {
    g_assetRootOverride = root.empty() ? std::filesystem::path{} : NormalizedAbsolutePath(root);
}

std::filesystem::path GameAssetRoot(const std::filesystem::path& scenePath,
    const std::filesystem::path& executableDirectory) {
    const std::filesystem::path scene = NormalizedAbsolutePath(scenePath);
    const std::filesystem::path executable = NormalizedAbsolutePath(executableDirectory);
    if (IsWithinRoot(executable, scene)) return executable;

    // Editor scenes commonly live in <project>/scenes while their serialized
    // dependencies remain <project>/assets, <project>/scripts, etc. Walk only
    // the scene's own ancestors; never consult cwd or ASTRA_SOURCE_DIR here.
    for (std::filesystem::path current = scene.parent_path(); !current.empty();
        current = current.parent_path()) {
        std::error_code code;
        const bool hasAssets = std::filesystem::is_directory(current / "assets", code) && !code;
        code.clear();
        const bool hasScripts = std::filesystem::is_directory(current / "scripts", code) && !code;
        code.clear();
        const bool hasProjectFile = std::filesystem::is_regular_file(current / "CMakeLists.txt", code) && !code;
        if (hasAssets || hasScripts || hasProjectFile) return current;
        const std::filesystem::path parent = current.parent_path();
        if (parent == current) break;
    }
    return scene.parent_path();
}

std::vector<std::filesystem::path> ProjectSearchRoots() {
    if (!g_assetRootOverride.empty()) return {g_assetRootOverride};
    std::vector<std::filesystem::path> roots = {
        ExecutableDirectory(), std::filesystem::current_path(), std::filesystem::path(ASTRA_SOURCE_DIR)};
    std::vector<std::filesystem::path> unique;
    for (const auto& root : roots) {
        if (root.empty()) continue;
        const std::filesystem::path normalized = root.lexically_normal();
        if (std::find(unique.begin(), unique.end(), normalized) == unique.end()) {
            unique.push_back(normalized);
        }
    }
    return unique;
}

std::filesystem::path LocateAsset(const std::filesystem::path& relativePath) {
    if (!g_assetRootOverride.empty()) {
        const std::filesystem::path candidate = IsolatedCandidate(relativePath);
        // Return the expected deployed location even when missing so errors
        // identify the asset that must be added to the export.
        return candidate;
    }

    const std::vector<std::filesystem::path> roots = ProjectSearchRoots();
    for (const auto& root : roots) {
        const std::filesystem::path candidate = root / relativePath;
        if (std::filesystem::exists(candidate)) return candidate;
    }

    // Return the expected deployed location to make the resulting error useful.
    return ExecutableDirectory() / relativePath;
}

std::string ReadTextFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot open text file: " + path.string());
    }
    std::ostringstream contents;
    contents << stream.rdbuf();
    return contents.str();
}

} // namespace astra
