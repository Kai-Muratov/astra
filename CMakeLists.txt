cmake_minimum_required(VERSION 3.20...4.2)
project(Astra VERSION 0.1.0 LANGUAGES C CXX)

# Visual Studio 2026 uses the "Visual Studio 18 2026" generator, added in
# CMake 4.2. Older CMake versions remain supported for VS 2022 and MinGW.
# See CMakePresets.json for the VS 2026 x64/v145 configuration.

option(ASTRA_BUILD_TESTS "Build portable engine tests" OFF)
option(ASTRA_DEPLOY_RUNTIME_DLLS "Scan and deploy non-system Windows runtime DLLs" ON)
set(ASTRA_RUNTIME_SEARCH_PATHS "" CACHE STRING "Additional directories for non-system Windows runtime DLLs")

add_library(astra_math INTERFACE)
target_include_directories(astra_math INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(astra_math INTERFACE cxx_std_17)

if(ASTRA_BUILD_TESTS)
    enable_testing()
endif()

function(astra_add_portable_tests)
    add_executable(astra_math_tests tests/MathTests.cpp)
    target_link_libraries(astra_math_tests PRIVATE astra_math)
    add_test(NAME astra_math_tests COMMAND astra_math_tests)

    add_executable(astra_animation_tests tests/AnimationTests.cpp src/scene/Animation.cpp)
    target_link_libraries(astra_animation_tests PRIVATE astra_math)
    add_test(NAME astra_animation_tests COMMAND astra_animation_tests)

    add_executable(astra_input_tests tests/InputTests.cpp src/core/Input.cpp)
    target_link_libraries(astra_input_tests PRIVATE astra_math)
    add_test(NAME astra_input_tests COMMAND astra_input_tests)
endfunction()

# The renderer is intentionally Windows-only. Portable tests remain buildable on
# other hosts so math and culling can be validated without pretending to run D3D.
if(NOT WIN32)
    if(ASTRA_BUILD_TESTS)
        astra_add_portable_tests()
        return()
    endif()
    message(FATAL_ERROR "Astra's DirectX 11 renderer requires Windows. On a non-Windows host, configure with -DASTRA_BUILD_TESTS=ON for portable tests only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(ASTRA_D3DCOMPILER_LIB d3dcompiler)
else()
    set(ASTRA_D3DCOMPILER_LIB d3dcompiler_47)
endif()
set(ASTRA_DIRECTX_LIBRARIES d3d11 dxgi ${ASTRA_D3DCOMPILER_LIB} dxguid winmm)
string(REPLACE ";" " " ASTRA_DIRECTX_LIBRARIES_DISPLAY "${ASTRA_DIRECTX_LIBRARIES}")

# Fail at configure time, rather than much later in main.cpp, when a MinGW
# installation lacks DirectX headers or matching import libraries. Do not cache
# these results: installing the missing packages and rerunning CMake must work.
include(CheckCXXSourceCompiles)
set(ASTRA_SAVED_REQUIRED_LIBRARIES "${CMAKE_REQUIRED_LIBRARIES}")
set(ASTRA_SAVED_TRY_COMPILE_TARGET_TYPE "${CMAKE_TRY_COMPILE_TARGET_TYPE}")
set(CMAKE_REQUIRED_LIBRARIES "")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
unset(ASTRA_DIRECTX11_HEADERS_OK)
unset(ASTRA_DIRECTX11_HEADERS_OK CACHE)
check_cxx_source_compiles([=[
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
int main() { return 0; }
]=] ASTRA_DIRECTX11_HEADERS_OK)
if(NOT ASTRA_DIRECTX11_HEADERS_OK)
    message(FATAL_ERROR
        "Astra requires compatible DirectX 11 headers, but the selected compiler "
        "${CMAKE_CXX_COMPILER} could not use them.\n"
        [=[For native Windows, open the MSYS2 UCRT64 terminal (not MSYS), do not use a legacy C:\MinGW toolchain, and run:
  pacman -S --needed git mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-headers mingw-w64-ucrt-x86_64-crt mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
Then rerun CMake with /ucrt64/bin/gcc.exe and /ucrt64/bin/g++.exe in a fresh build directory. See README.md and the configure log above. Do not mix GCC with MSVC Windows SDK headers.]=])
endif()

unset(ASTRA_DIRECTX11_LIBRARIES_OK)
unset(ASTRA_DIRECTX11_LIBRARIES_OK CACHE)
set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
set(CMAKE_REQUIRED_LIBRARIES ${ASTRA_DIRECTX_LIBRARIES})
check_cxx_source_compiles([=[
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
using CreateDeviceFunction = decltype(&D3D11CreateDeviceAndSwapChain);
using CompileShaderFunction = decltype(&D3DCompileFromFile);
CreateDeviceFunction volatile createDevice = &D3D11CreateDeviceAndSwapChain;
CompileShaderFunction volatile compileShader = &D3DCompileFromFile;
const GUID* volatile deviceGuid = &IID_IDXGIDevice1;
int main() {
    return createDevice && compileShader && deviceGuid ? 0 : 1;
}
]=] ASTRA_DIRECTX11_LIBRARIES_OK)
set(CMAKE_REQUIRED_LIBRARIES "${ASTRA_SAVED_REQUIRED_LIBRARIES}")
set(CMAKE_TRY_COMPILE_TARGET_TYPE "${ASTRA_SAVED_TRY_COMPILE_TARGET_TYPE}")
unset(ASTRA_SAVED_REQUIRED_LIBRARIES)
unset(ASTRA_SAVED_TRY_COMPILE_TARGET_TYPE)
if(NOT ASTRA_DIRECTX11_LIBRARIES_OK)
    message(FATAL_ERROR
        "Astra found the DirectX 11 headers but could not link the required import libraries: "
        "${ASTRA_DIRECTX_LIBRARIES_DISPLAY}.\n"
        [=[Install the matching MinGW-w64 CRT package and use one consistent toolchain/architecture:
  pacman -S --needed mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-headers mingw-w64-ucrt-x86_64-crt
Rerun CMake from MSYS2 UCRT64 in a fresh build directory. See README.md and the configure log above.]=])
endif()

include(FetchContent)
FetchContent_Declare(lua
    GIT_REPOSITORY https://github.com/lua/lua.git
    GIT_TAG v5.4.7
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(lua)

set(LUA_SOURCES
    lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c
    llex.c lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c
    ltable.c ltm.c lundump.c lvm.c lzio.c
    lauxlib.c lbaselib.c lcorolib.c ldblib.c liolib.c lmathlib.c
    loadlib.c loslib.c lstrlib.c ltablib.c lutf8lib.c linit.c
)
list(TRANSFORM LUA_SOURCES PREPEND "${lua_SOURCE_DIR}/")
add_library(lua STATIC ${LUA_SOURCES})
target_include_directories(lua PUBLIC "${lua_SOURCE_DIR}")
if(WIN32)
    # luaconf.h already defines LUA_USE_WINDOWS on Win32.
    target_compile_definitions(lua PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_library(astra_imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_demo.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
)
target_include_directories(astra_imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
target_compile_features(astra_imgui PUBLIC cxx_std_17)
target_compile_definitions(astra_imgui PRIVATE
    IMGUI_IMPL_WIN32_DISABLE_GAMEPAD
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
)
target_link_libraries(astra_imgui PUBLIC
    ${ASTRA_DIRECTX_LIBRARIES}
    dwmapi
    gdi32
    imm32
    user32
    shell32
)

set(ASTRA_SOURCES
    src/main.cpp
    src/audio/AudioSystem.cpp
    src/editor/Editor.cpp
    src/core/FileSystem.cpp
    src/core/Input.cpp
    src/core/Log.cpp
    src/core/Timer.cpp
    src/core/Window.cpp
    src/graphics/Graphics.cpp
    src/graphics/Mesh.cpp
    src/graphics/Renderer.cpp
    src/graphics/ResourceManager.cpp
    src/graphics/Shader.cpp
    src/graphics/Texture.cpp
    src/scene/Animation.cpp
    src/scene/Material.cpp
    src/scene/Model.cpp
    src/scene/ModelLoader.cpp
    src/scene/Scene.cpp
    src/scripting/ScriptEngine.cpp
)

add_executable(astra ${ASTRA_SOURCES})
target_compile_features(astra PRIVATE cxx_std_17)
target_include_directories(astra PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
)
target_compile_definitions(astra PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    ASTRA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(astra PRIVATE lua astra_imgui ${ASTRA_DIRECTX_LIBRARIES})

if(MSVC)
    # Keep C++17 and source encoding explicit with both v143 and v145 (VS 2026).
    target_compile_options(astra PRIVATE /W4 /permissive- /EHsc /MP /Zc:__cplusplus /utf-8)
else()
    target_compile_options(astra PRIVATE -Wall -Wextra -Wpedantic)
endif()

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" PREFIX "src" FILES ${ASTRA_SOURCES})
set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT astra)
set_target_properties(astra PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:astra>")

add_custom_command(TARGET astra POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:astra>/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts" "$<TARGET_FILE_DIR:astra>/scripts"
    COMMENT "Deploying Astra shaders, materials, audio and Lua scripts"
)

if(ASTRA_DEPLOY_RUNTIME_DLLS AND NOT MSVC)
    if(CMAKE_OBJDUMP AND EXISTS "${CMAKE_OBJDUMP}")
        set(ASTRA_OBJDUMP_EXECUTABLE "${CMAKE_OBJDUMP}")
    else()
        find_program(ASTRA_OBJDUMP_EXECUTABLE
            NAMES objdump llvm-objdump x86_64-w64-mingw32-objdump)
    endif()
    if(ASTRA_OBJDUMP_EXECUTABLE)
        set(ASTRA_RUNTIME_SCAN_PATHS
            ${CMAKE_C_IMPLICIT_LINK_DIRECTORIES}
            ${CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES}
            ${ASTRA_RUNTIME_SEARCH_PATHS}
        )
        add_custom_command(TARGET astra POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DASTRA_EXECUTABLE=$<TARGET_FILE:astra>"
                "-DASTRA_OUTPUT_DIR=$<TARGET_FILE_DIR:astra>"
                "-DASTRA_OBJDUMP=${ASTRA_OBJDUMP_EXECUTABLE}"
                "-DASTRA_C_COMPILER=${CMAKE_C_COMPILER}"
                "-DASTRA_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
                "-DASTRA_RUNTIME_SEARCH_PATHS=${ASTRA_RUNTIME_SCAN_PATHS}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployRuntimeDependencies.cmake"
            COMMENT "Inventorying PE imports and deploying non-system runtime DLLs"
            VERBATIM
        )
    else()
        message(WARNING "ASTRA_DEPLOY_RUNTIME_DLLS is ON, but no objdump/llvm-objdump was found; runtime imports will not be scanned")
    endif()
endif()

if(ASTRA_BUILD_TESTS)
    astra_add_portable_tests()
endif()
