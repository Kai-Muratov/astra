#pragma once

#include <cstdint>
#include <string>

#include <windows.h>

#include "core/Input.h"

namespace astra {

class Window {
public:
    Window() = default;
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool Create(HINSTANCE instance, const std::wstring& title, std::uint32_t width, std::uint32_t height);
    void Destroy();
    void PollEvents();

    bool IsRunning() const { return m_running; }
    HWND Handle() const { return m_handle; }
    std::uint32_t Width() const { return m_width; }
    std::uint32_t Height() const { return m_height; }
    Input& GetInput() { return m_input; }
    const Input& GetInput() const { return m_input; }

    void SetTitle(const std::wstring& title);

private:
    static LRESULT CALLBACK WindowProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    HWND m_handle = nullptr;
    bool m_running = false;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    Input m_input;
};

} // namespace astra
