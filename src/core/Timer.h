#pragma once

#include <chrono>

#ifdef _WIN32
#include <windows.h>
#endif

namespace astra {

class Timer {
public:
    Timer();

    void Reset();
    // Seconds since the previous Tick call.
    double Tick();
    double Elapsed() const;

private:
#ifdef _WIN32
    long long m_frequency = 0;
    long long m_start = 0;
    long long m_previous = 0;
#else
    std::chrono::steady_clock::time_point m_start;
    std::chrono::steady_clock::time_point m_previous;
#endif
};

} // namespace astra
