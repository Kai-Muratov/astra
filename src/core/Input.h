#pragma once

#include <array>
#include <cstdint>

#include "core/Math.h"

namespace astra {

class Input {
public:
    void OnKey(std::uint32_t virtualKey, bool down, bool repeat);
    void OnMouseMove(int x, int y);
    void OnMouseButton(std::uint32_t button, bool down);
    void OnMouseWheel(int delta);
    void Reset();
    // Capture-boundary variants preserve only presses latched in the current
    // frame when enabling, so a fresh viewport click is not discarded.
    void ResetKeyboard(bool preserveFreshPresses);
    void ResetMouse(bool preserveFreshPresses);

    bool IsKeyDown(std::uint32_t virtualKey) const;
    bool WasKeyPressed(std::uint32_t virtualKey) const;
    bool IsMouseDown(std::uint32_t button) const;
    bool WasMousePressed(std::uint32_t button) const;
    Vec2 MousePosition() const { return m_mousePosition; }
    Vec2 MouseDelta() const { return m_mouseDelta; }
    int MouseWheel() const { return m_mouseWheel; }

    // Called after each fixed logic step. Press latches deliberately survive
    // render frames that do not run a fixed step (e.g. 144 Hz rendering).
    void EndLogicalStep();

private:
    std::array<bool, 256> m_keys{};
    std::array<bool, 256> m_keyPressed{};
    std::array<bool, 8> m_mouseButtons{};
    std::array<bool, 8> m_mousePressed{};
    Vec2 m_mousePosition{};
    Vec2 m_mouseDelta{};
    bool m_hasMousePosition = false;
    int m_mouseWheel = 0;
};

} // namespace astra
