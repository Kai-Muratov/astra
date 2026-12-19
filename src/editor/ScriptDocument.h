#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace astra {

// File-backed text model for the simple editor. Editing never executes Lua;
// Save replaces the file atomically and Reload explicitly discards edits.
class ScriptDocument {
public:
    static constexpr std::size_t MaxBytes = 16u * 1024u * 1024u;

    bool IsOpen() const { return !m_path.empty(); }
    const std::filesystem::path& Path() const { return m_path; }
    const std::string& Text() const { return m_text; }
    std::string& Text() { return m_text; }
    bool Dirty() const { return m_text != m_savedText; }

    // A failed Open preserves the current document and its unsaved edits.
    bool Open(const std::filesystem::path& path, std::string& error);
    bool Reload(std::string& error) { return Open(m_path, error); }
    bool Save(std::string& error);
    void Close();

private:
    std::filesystem::path m_path;
    std::string m_text;
    std::string m_savedText;
};

} // namespace astra
