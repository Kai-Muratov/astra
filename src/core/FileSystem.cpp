#include "core/FileSystem.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#endif

#ifndef ASTRA_SOURCE_DIR
#define ASTRA_SOURCE_DIR "."
#endif

namespace astra {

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

std::filesystem::path LocateAsset(const std::filesystem::path& relativePath) {
    const std::filesystem::path executablePath = ExecutableDirectory() / relativePath;
    if (std::filesystem::exists(executablePath)) {
        return executablePath;
    }

    const std::filesystem::path currentPath = std::filesystem::current_path() / relativePath;
    if (std::filesystem::exists(currentPath)) {
        return currentPath;
    }

    const std::filesystem::path sourcePath = std::filesystem::path(ASTRA_SOURCE_DIR) / relativePath;
    if (std::filesystem::exists(sourcePath)) {
        return sourcePath;
    }

    // Return the expected deployed location to make the resulting error useful.
    return executablePath;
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
