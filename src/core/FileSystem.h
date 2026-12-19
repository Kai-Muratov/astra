#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace astra {

std::filesystem::path ExecutableDirectory();
// Stable identity for file-backed caches; unlike a lexical relative path this
// cannot alias equal names in different working directories or asset roots.
std::filesystem::path NormalizedAbsolutePath(const std::filesystem::path& path);
std::string PathCacheKey(const std::filesystem::path& path);
std::string FormatByteSize(std::uint64_t bytes);
// Ordered roots used by the editor and by project-relative scene paths.
std::vector<std::filesystem::path> ProjectSearchRoots();
// Game mode uses an isolated deployed root instead of falling back to a
// developer's source/current directories. Empty clears the override.
void SetAssetRootOverride(const std::filesystem::path& root);
// Exported scenes use their executable directory as the isolated root. An
// explicit developer scene outside that directory uses its nearest project
// ancestor, never the process cwd or a source-tree fallback.
std::filesystem::path GameAssetRoot(const std::filesystem::path& scenePath,
    const std::filesystem::path& executableDirectory);
// Search order: executable directory, current directory, then the source tree.
// In isolated game mode, paths escaping the override root are rejected.
std::filesystem::path LocateAsset(const std::filesystem::path& relativePath);
std::string ReadTextFile(const std::filesystem::path& path);

} // namespace astra
