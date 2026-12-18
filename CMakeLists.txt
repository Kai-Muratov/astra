cmake_minimum_required(VERSION 3.20...4.2)
project(Astra VERSION 0.1.0 LANGUAGES C CXX)

# Visual Studio 2026 uses the "Visual Studio 18 2026" generator, added in
# CMake 4.2. Older CMake versions remain supported for VS 2022 and MinGW.
# See CMakePresets.json for the VS 2026 x64/v145 configuration.

option(ASTRA_BUILD_TESTS "Build portable engine tests" OFF)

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

set(ASTRA_SOURCES
    src/main.cpp
    src/audio/AudioSystem.cpp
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
if(MSVC)
    set(ASTRA_D3DCOMPILER_LIB d3dcompiler)
else()
    set(ASTRA_D3DCOMPILER_LIB d3dcompiler_47)
endif()
target_link_libraries(astra PRIVATE lua d3d11 dxgi ${ASTRA_D3DCOMPILER_LIB} dxguid winmm)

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

if(ASTRA_BUILD_TESTS)
    astra_add_portable_tests()
endif()
