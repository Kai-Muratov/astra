#include "editor/ScriptDocument.h"

#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace astra {
namespace {

bool ReadScript(const std::filesystem::path& path, std::string& text, std::string& error) {
    error.clear();
    if (path.empty()) {
        error = "No script file is selected";
        return false;
    }
    std::error_code code;
    const std::uintmax_t size = std::filesystem::file_size(path, code);
    if (code) {
        error = "Could not inspect script '" + path.string() + "': " + code.message();
        return false;
    }
    if (size > ScriptDocument::MaxBytes) {
        error = "Script exceeds the 16 MiB editor limit: " + path.string();
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "Could not open script '" + path.string() + "'";
        return false;
    }
    std::ostringstream contents;
    contents << stream.rdbuf();
    if (stream.bad()) {
        error = "Could not read script '" + path.string() + "'";
        return false;
    }
    text = contents.str();
    if (text.size() > ScriptDocument::MaxBytes) {
        error = "Script exceeds the 16 MiB editor limit: " + path.string();
        return false;
    }
    if (text.find('\0') != std::string::npos) {
        error = "Script contains NUL bytes and is not editable as Lua text: " + path.string();
        return false;
    }
    return true;
}

void RemoveTemporary(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

} // namespace

bool ScriptDocument::Open(const std::filesystem::path& path, std::string& error) {
    const std::filesystem::path requested = path;
    std::string loaded;
    if (!ReadScript(requested, loaded, error)) return false;
    m_path = requested;
    m_text = std::move(loaded);
    m_savedText = m_text;
    error.clear();
    return true;
}

bool ScriptDocument::Save(std::string& error) {
    error.clear();
    if (!IsOpen()) {
        error = "No script file is selected";
        return false;
    }
    if (m_text.size() > MaxBytes) {
        error = "Script exceeds the 16 MiB editor limit";
        return false;
    }
    if (m_text.find('\0') != std::string::npos) {
        error = "Script contains NUL bytes and cannot be saved as Lua text";
        return false;
    }

    std::filesystem::path temporary = m_path;
    temporary += ".tmp";
    try {
        bool written = false;
        {
            std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
            if (!stream) {
                error = "Could not open temporary script '" + temporary.string() + "'";
                RemoveTemporary(temporary);
                return false;
            }
            stream.write(m_text.data(), static_cast<std::streamsize>(m_text.size()));
            stream.flush();
            written = static_cast<bool>(stream);
        }
        if (!written) {
            RemoveTemporary(temporary);
            error = "Could not write temporary script '" + temporary.string() + "'";
            return false;
        }
#ifdef _WIN32
        if (!MoveFileExW(temporary.wstring().c_str(), m_path.wstring().c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const DWORD code = GetLastError();
            RemoveTemporary(temporary);
            error = "Could not replace script '" + m_path.string() + "', Windows error " +
                std::to_string(code);
            return false;
        }
#else
        std::error_code code;
        std::filesystem::rename(temporary, m_path, code);
        if (code) {
            RemoveTemporary(temporary);
            error = "Could not replace script '" + m_path.string() + "': " + code.message();
            return false;
        }
#endif
        m_savedText = m_text;
        return true;
    } catch (const std::exception& exception) {
        RemoveTemporary(temporary);
        error = "Could not save script '" + m_path.string() + "': " + exception.what();
        return false;
    }
}

void ScriptDocument::Close() {
    m_path.clear();
    m_text.clear();
    m_savedText.clear();
}

} // namespace astra
