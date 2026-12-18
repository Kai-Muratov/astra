# Dear ImGui (vendored)

- Upstream: https://github.com/ocornut/imgui
- Release tag: `v1.92.9b-docking`
- Commit: `b48d1afbe8ee8b238e2961dc363a949dd7304e23`
- API version: `1.92.9b` (`IMGUI_VERSION_NUM == 19291`)
- License: MIT; see `LICENSE.txt`.

This is the stable docking-branch release, not the moving master branch. The
engine uses the core sources plus the Win32 and DirectX 11 backends. Docking is
enabled inside Astra's single OS window; platform multi-viewports are not
enabled. `IMGUI_IMPL_WIN32_DISABLE_GAMEPAD` is set by CMake because Astra does
not currently expose gamepad input.

The files are vendored so offline and cross-builds do not depend on FetchContent
or a moving dependency revision. Update them as a complete, tagged set rather
than mixing backend and core versions.
