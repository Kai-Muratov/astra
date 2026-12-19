#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace astra {

enum class AssetKind {
    File,
    Directory,
    Model,
    Image,
    Scene,
    Script,
    Material,
    Audio,
};

struct AssetEntry {
    std::filesystem::path FullPath;
    std::string RelativePath;
    AssetKind Kind = AssetKind::File;
    std::uint64_t Size = 0;
    bool Directory = false;
};

class AssetCatalog {
public:
    bool SetRoot(const std::filesystem::path& root, std::string& error);
    void Refresh();

    const std::filesystem::path& Root() const { return m_root; }
    const std::vector<AssetEntry>& Entries() const { return m_entries; }
    const std::string& LastError() const { return m_lastError; }

    static AssetKind Classify(const std::filesystem::path& path);
    static bool IsAnimationCandidate(const std::filesystem::path& path);
    static bool IsPreviewable(AssetKind kind, const std::filesystem::path& path);
    static std::string KindName(AssetKind kind);

private:
    std::filesystem::path m_root;
    std::vector<AssetEntry> m_entries;
    std::string m_lastError;
};

} // namespace astra
