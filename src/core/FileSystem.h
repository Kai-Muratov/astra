#pragma once

#include <filesystem>
#include <string>

namespace astra {

std::filesystem::path ExecutableDirectory();
// Search order: executable directory, current directory, then the source tree.
std::filesystem::path LocateAsset(const std::filesystem::path& relativePath);
std::string ReadTextFile(const std::filesystem::path& path);

} // namespace astra
