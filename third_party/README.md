# Bundled dependencies

The exact sources/headers and their licenses are included so cgltf, stb_image, miniaudio and Dear ImGui do not need a package manager.

| Library | Upstream revision | Notes |
|---|---|---|
| cgltf | `85cd62382dfea638278962690cf515023f33ed00` | glTF 2.0/GLB parsing; MIT license in `cgltf/LICENSE` |
| stb_image | `21866938dc8288aec83f31bb02e655a0d3847cd7` | PNG/JPG decoding; license in `stb/LICENSE` |
| miniaudio | 0.11.26, `877ea4a7c2601c7b0f2a44e83dfac42e6470fea6` | Audio engine; license in `miniaudio/LICENSE` |
| Dear ImGui | 1.92.9b docking, `b48d1afbe8ee8b238e2961dc363a949dd7304e23` | Editor/UI and Win32/D3D11 backends; MIT license in `imgui/LICENSE.txt` |

Lua 5.4.7 is fetched from the official `lua/lua` repository by CMake `FetchContent` and built from its C sources. Its license is included in the fetched source tree. No prebuilt binaries are downloaded. See `imgui/README.md` for the pinned ImGui tag and update policy.
