#include "core/Timer.h"

namespace astra {

Timer::Timer() {
    Reset();
}

void Timer::Reset() {
#ifdef _WIN32
    LARGE_INTEGER frequency{};
    LARGE_INTEGER now{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    m_frequency = frequency.QuadPart;
    m_start = now.QuadPart;
    m_previous = now.QuadPart;
#else
    m_start = std::chrono::steady_clock::now();
    m_previous = m_start;
#endif
}

double Timer::Tick() {
#ifdef _WIN32
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    const double delta = m_frequency > 0
        ? static_cast<double>(now.QuadPart - m_previous) / static_cast<double>(m_frequency)
        : 0.0;
    m_previous = now.QuadPart;
    return delta;
#else
    const auto now = std::chrono::steady_clock::now();
    const double delta = std::chrono::duration<double>(now - m_previous).count();
    m_previous = now;
    return delta;
#endif
}

double Timer::Elapsed() const {
#ifdef _WIN32
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return m_frequency > 0
        ? static_cast<double>(now.QuadPart - m_start) / static_cast<double>(m_frequency)
        : 0.0;
#else
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count();
#endif
}

} // namespace astra
