#include "core/Input.h"

namespace astra {

void Input::OnKey(std::uint32_t virtualKey, bool down, bool repeat) {
    if (virtualKey >= m_keys.size()) {
        return;
    }
    m_keys[virtualKey] = down;
    if (down && !repeat) {
        m_keyPressed[virtualKey] = true;
    }
}

void Input::OnMouseMove(int x, int y) {
    const Vec2 position{static_cast<float>(x), static_cast<float>(y)};
    if (m_hasMousePosition) {
        m_mouseDelta += position - m_mousePosition;
    }
    m_mousePosition = position;
    m_hasMousePosition = true;
}

void Input::OnMouseButton(std::uint32_t button, bool down) {
    if (button >= m_mouseButtons.size()) {
        return;
    }
    m_mouseButtons[button] = down;
    if (down) {
        m_mousePressed[button] = true;
    }
}

void Input::OnMouseWheel(int delta) {
    m_mouseWheel += delta;
}

void Input::ResetKeyboard(bool preserveFreshPresses) {
    const auto wasDown = m_keys;
    const auto wasPressed = m_keyPressed;
    m_keys.fill(false);
    m_keyPressed.fill(false);
    if (preserveFreshPresses) {
        for (std::size_t index = 0; index < m_keys.size(); ++index) {
            if (wasPressed[index]) {
                m_keys[index] = wasDown[index];
                m_keyPressed[index] = true;
            }
        }
    }
}

void Input::ResetMouse(bool preserveFreshPresses) {
    const auto wasDown = m_mouseButtons;
    const auto wasPressed = m_mousePressed;
    m_mouseButtons.fill(false);
    m_mousePressed.fill(false);
    m_mouseDelta = {};
    m_mouseWheel = 0;
    m_hasMousePosition = false;
    if (preserveFreshPresses) {
        for (std::size_t index = 0; index < m_mouseButtons.size(); ++index) {
            if (wasPressed[index]) {
                m_mouseButtons[index] = wasDown[index];
                m_mousePressed[index] = true;
            }
        }
    }
}

void Input::Reset() {
    ResetKeyboard(false);
    ResetMouse(false);
}

bool Input::IsKeyDown(std::uint32_t virtualKey) const {
    return virtualKey < m_keys.size() && m_keys[virtualKey];
}

bool Input::WasKeyPressed(std::uint32_t virtualKey) const {
    return virtualKey < m_keyPressed.size() && m_keyPressed[virtualKey];
}

bool Input::IsMouseDown(std::uint32_t button) const {
    return button < m_mouseButtons.size() && m_mouseButtons[button];
}

bool Input::WasMousePressed(std::uint32_t button) const {
    return button < m_mousePressed.size() && m_mousePressed[button];
}

void Input::EndLogicalStep() {
    m_keyPressed.fill(false);
    m_mousePressed.fill(false);
    m_mouseDelta = {};
    m_mouseWheel = 0;
}

} // namespace astra
