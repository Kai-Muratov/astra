#include "core/Log.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace astra {

std::mutex Log::s_mutex;
std::ofstream Log::s_file;

void Log::Initialize(const std::string& filePath) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_file.is_open()) {
        s_file.close();
    }
    s_file.open(filePath, std::ios::out | std::ios::app);
}

void Log::Shutdown() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_file.is_open()) {
        s_file.flush();
        s_file.close();
    }
}

void Log::Info(const std::string& message) { Write("INFO", message); }
void Log::Warn(const std::string& message) { Write("WARN", message); }
void Log::Error(const std::string& message) { Write("ERROR", message); }

void Log::Write(const char* level, const std::string& message) {
    std::lock_guard<std::mutex> lock(s_mutex);

    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif

    std::ostringstream line;
    line << std::put_time(&localTime, "%H:%M:%S") << " [" << level << "] " << message;

    if (level[0] == 'E') {
        std::cerr << line.str() << std::endl;
    } else {
        std::cout << line.str() << std::endl;
    }
    if (s_file.is_open()) {
        s_file << line.str() << '\n';
        s_file.flush();
    }
}

} // namespace astra
