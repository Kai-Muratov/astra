#pragma once

#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>

#include <sstream>
#include <stdexcept>
#include <utility>

namespace astra {

// Minimal COM smart pointer. Unlike WRL this is also available with MinGW-w64.
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* pointer) : m_pointer(pointer) {
        if (m_pointer) m_pointer->AddRef();
    }
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr& other) : m_pointer(other.m_pointer) {
        if (m_pointer) m_pointer->AddRef();
    }
    ComPtr(ComPtr&& other) noexcept : m_pointer(other.m_pointer) {
        other.m_pointer = nullptr;
    }
    ComPtr& operator=(const ComPtr& other) {
        if (this != &other) {
            Reset();
            m_pointer = other.m_pointer;
            if (m_pointer) m_pointer->AddRef();
        }
        return *this;
    }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            m_pointer = other.m_pointer;
            other.m_pointer = nullptr;
        }
        return *this;
    }

    void Reset() {
        if (m_pointer) {
            m_pointer->Release();
            m_pointer = nullptr;
        }
    }

    // Releases the current object and returns storage for an output parameter.
    T** Put() {
        Reset();
        return &m_pointer;
    }

    T* Get() const { return m_pointer; }
    T* operator->() const { return m_pointer; }
    explicit operator bool() const { return m_pointer != nullptr; }

private:
    T* m_pointer = nullptr;
};

inline void ThrowIfFailed(HRESULT result, const char* operation) {
    if (SUCCEEDED(result)) {
        return;
    }
    std::ostringstream message;
    message << operation << " failed (HRESULT 0x" << std::hex
            << static_cast<unsigned long>(result) << ')';
    throw std::runtime_error(message.str());
}

} // namespace astra
