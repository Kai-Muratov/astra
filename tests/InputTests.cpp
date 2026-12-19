#include <cstdlib>
#include <iostream>

#include "core/Input.h"

int main() {
    astra::Input input;
    int failures = 0;
    auto expect = [&](bool condition, const char* message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };

    input.OnKey(87, true, false);
    expect(input.IsKeyDown(87), "key is down");
    expect(input.WasKeyPressed(87), "initial press is latched");
    input.EndLogicalStep();
    expect(input.IsKeyDown(87), "key remains down after logical step");
    expect(!input.WasKeyPressed(87), "press latch clears after logical step");
    input.OnKey(87, true, true);
    expect(!input.WasKeyPressed(87), "auto-repeat does not create a new press");
    input.OnKey(87, false, false);
    expect(!input.IsKeyDown(87), "key release");

    input.OnKey(32, true, false);
    input.OnKey(32, false, false);
    expect(input.WasKeyPressed(32), "press survives release before a fixed step");
    expect(!input.IsKeyDown(32), "released key is not down");
    input.EndLogicalStep();
    expect(!input.WasKeyPressed(32), "latched press clears later");

    input.OnMouseMove(10, 20);
    input.OnMouseMove(15, 25);
    expect(input.MouseDelta().x == 5 && input.MouseDelta().y == 5, "mouse delta accumulates");
    input.OnMouseButton(0, true);
    expect(input.WasMousePressed(0), "mouse press latch");
    input.EndLogicalStep();
    expect(input.MouseDelta().x == 0 && input.MouseDelta().y == 0, "mouse delta clears logically");
    expect(!input.WasMousePressed(0) && input.IsMouseDown(0), "mouse state and latch are independent");

    input.OnMouseWheel(120);
    input.OnMouseWheel(-20);
    expect(input.MouseWheel() == 100, "raw Win32 wheel deltas accumulate without unit conversion");
    input.EndLogicalStep();
    expect(input.MouseWheel() == 0, "wheel accumulation clears after a logical step");
    input.OnMouseWheel(120);
    input.ResetMouse(true);
    expect(input.MouseWheel() == 0, "capture reset clears stale wheel input");

    input.OnKey(65, true, false);
    input.EndLogicalStep();
    input.ResetKeyboard(true);
    expect(!input.IsKeyDown(65) && !input.WasKeyPressed(65),
        "enabling capture clears a stale held key");
    input.OnKey(66, true, false);
    input.ResetKeyboard(true);
    expect(input.IsKeyDown(66) && input.WasKeyPressed(66),
        "enabling capture preserves a fresh key press");
    input.OnKey(67, true, false);
    input.OnKey(67, false, false);
    input.ResetKeyboard(true);
    expect(!input.IsKeyDown(67) && input.WasKeyPressed(67),
        "fresh press survives release without becoming held");
    input.ResetKeyboard(false);
    expect(!input.WasKeyPressed(66) && !input.WasKeyPressed(67),
        "disabling capture clears key latches");

    input.OnMouseButton(0, false);
    input.OnMouseButton(0, true);
    input.ResetMouse(true);
    expect(input.IsMouseDown(0) && input.WasMousePressed(0),
        "enabling capture preserves a fresh viewport click");
    input.ResetMouse(false);
    expect(!input.IsMouseDown(0) && !input.WasMousePressed(0),
        "disabling capture clears mouse state");

    if (failures == 0) std::cout << "All input tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
