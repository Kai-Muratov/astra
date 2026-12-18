#pragma once

#include <fstream>
#include <mutex>
#include <string>

namespace astra {

// Small thread-safe logger. The demo also keeps a console attached so shader and
// asset errors are visible when running a MinGW build.
class Log {
public:
    static void Initialize(const std::string& filePath);
    static void Shutdown();

    static void Info(const std::string& message);
    static void Warn(const std::string& message);
    static void Error(const std::string& message);

private:
    static void Write(const char* level, const std::string& message);

    static std::mutex s_mutex;
    static std::ofstream s_file;
};

} // namespace astra
