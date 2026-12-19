#include "core/Window.h"

#include <stdexcept>

namespace astra {
namespace {
constexpr wchar_t kWindowClassName[] = L"AstraEngineWindow";
}

Window::~Window() {
    Destroy();
}

bool Window::Create(HINSTANCE instance, const std::wstring& title, std::uint32_t width, std::uint32_t height) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    windowClass.lpfnWndProc = &Window::WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    m_width = width;
    m_height = height;
    RECT rectangle{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRect(&rectangle, WS_OVERLAPPEDWINDOW, FALSE);

    m_handle = CreateWindowExW(
        0,
        kWindowClassName,
        title.c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rectangle.right - rectangle.left,
        rectangle.bottom - rectangle.top,
        nullptr,
        nullptr,
        instance,
        this);
    if (!m_handle) {
        return false;
    }

    m_running = true;
    ShowWindow(m_handle, SW_SHOW);
    UpdateWindow(m_handle);
    return true;
}

void Window::Destroy() {
    if (m_handle && IsWindow(m_handle)) {
        DestroyWindow(m_handle);
    }
    m_handle = nullptr;
    m_running = false;
}

void Window::PollEvents() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            m_running = false;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

void Window::SetTitle(const std::wstring& title) {
    if (m_handle) {
        SetWindowTextW(m_handle, title.c_str());
    }
}

LRESULT CALLBACK Window::WindowProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam) {
    Window* window = reinterpret_cast<Window*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        window = static_cast<Window*>(create->lpCreateParams);
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        window->m_handle = handle;
    }

    if (window) {
        if (window->m_messageHandler) {
            const LRESULT handled = window->m_messageHandler(
                handle, message, wParam, lParam, window->m_messageHandlerUserData);
            if (handled != 0) return handled;
        }
        return window->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(handle, message, wParam, lParam);
}

LRESULT Window::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CLOSE:
        DestroyWindow(m_handle);
        return 0;
    case WM_DESTROY:
        m_running = false;
        PostQuitMessage(0);
        return 0;
    case WM_SIZE: {
        const std::uint32_t width = static_cast<std::uint32_t>(LOWORD(lParam));
        const std::uint32_t height = static_cast<std::uint32_t>(HIWORD(lParam));
        if (wParam == SIZE_MINIMIZED) {
            m_width = 0;
            m_height = 0;
        } else {
            m_width = width;
            m_height = height;
        }
        return 0;
    }
    case WM_KEYDOWN:
        m_input.OnKey(static_cast<std::uint32_t>(wParam), true, (lParam & (1 << 30)) != 0);
        return 0;
    case WM_SYSKEYDOWN:
        m_input.OnKey(static_cast<std::uint32_t>(wParam), true, (lParam & (1 << 30)) != 0);
        break; // Preserve Alt+F4 and other system commands.
    case WM_KEYUP:
        m_input.OnKey(static_cast<std::uint32_t>(wParam), false, false);
        return 0;
    case WM_SYSKEYUP:
        m_input.OnKey(static_cast<std::uint32_t>(wParam), false, false);
        break;
    case WM_KILLFOCUS:
        m_input.Reset();
        return 0;
    case WM_MOUSEMOVE:
        m_input.OnMouseMove(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
        return 0;
    case WM_LBUTTONDOWN:
        m_input.OnMouseButton(0, true);
        SetCapture(m_handle);
        return 0;
    case WM_LBUTTONUP:
        m_input.OnMouseButton(0, false);
        if (!m_input.IsMouseDown(1) && !m_input.IsMouseDown(2)) ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN:
        m_input.OnMouseButton(1, true);
        SetCapture(m_handle);
        return 0;
    case WM_RBUTTONUP:
        m_input.OnMouseButton(1, false);
        if (!m_input.IsMouseDown(0) && !m_input.IsMouseDown(2)) ReleaseCapture();
        return 0;
    case WM_MBUTTONDOWN:
        m_input.OnMouseButton(2, true);
        SetCapture(m_handle);
        return 0;
    case WM_MBUTTONUP:
        m_input.OnMouseButton(2, false);
        if (!m_input.IsMouseDown(0) && !m_input.IsMouseDown(1)) ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL:
        m_input.OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    case WM_ERASEBKGND:
        return 1;
    default:
        break;
    }
    return DefWindowProcW(m_handle, message, wParam, lParam);
}

} // namespace astra
