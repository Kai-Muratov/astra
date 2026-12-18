#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace astra {

enum class GpuResourceKind : std::size_t { Texture = 0, Mesh = 1, Count = 2 };

struct GpuMemorySnapshot {
    std::uint64_t TextureCurrent = 0;
    std::uint64_t TexturePeak = 0;
    std::uint64_t MeshCurrent = 0;
    std::uint64_t MeshPeak = 0;

    std::uint64_t CurrentTotal() const { return TextureCurrent + MeshCurrent; }
    std::uint64_t PeakTotal() const { return TexturePeak + MeshPeak; }
};

class GpuMemoryTracker {
public:
    void Add(GpuResourceKind kind, std::uint64_t bytes) {
        const std::size_t index = static_cast<std::size_t>(kind);
        const std::uint64_t current = m_current[index].fetch_add(bytes) + bytes;
        std::uint64_t peak = m_peak[index].load();
        while (current > peak && !m_peak[index].compare_exchange_weak(peak, current)) {
        }
    }

    void Remove(GpuResourceKind kind, std::uint64_t bytes) {
        m_current[static_cast<std::size_t>(kind)].fetch_sub(bytes);
    }

    GpuMemorySnapshot Snapshot() const {
        return {
            m_current[0].load(), m_peak[0].load(),
            m_current[1].load(), m_peak[1].load()
        };
    }

private:
    std::atomic<std::uint64_t> m_current[2]{};
    std::atomic<std::uint64_t> m_peak[2]{};
};

class GpuMemoryAllocation {
public:
    GpuMemoryAllocation(std::shared_ptr<GpuMemoryTracker> tracker, GpuResourceKind kind, std::uint64_t bytes)
        : m_tracker(std::move(tracker)), m_kind(kind), m_bytes(bytes) {
        if (m_tracker) m_tracker->Add(m_kind, m_bytes);
    }
    ~GpuMemoryAllocation() {
        if (m_tracker) m_tracker->Remove(m_kind, m_bytes);
    }

    GpuMemoryAllocation(const GpuMemoryAllocation&) = delete;
    GpuMemoryAllocation& operator=(const GpuMemoryAllocation&) = delete;

    std::uint64_t Bytes() const { return m_bytes; }

private:
    std::shared_ptr<GpuMemoryTracker> m_tracker;
    GpuResourceKind m_kind;
    std::uint64_t m_bytes;
};

} // namespace astra
