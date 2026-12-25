cmake_minimum_required(VERSION 3.22)
project(bo1port LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# The DXVK requirement tables (bo1/vk_requirements_gen.inc) use structures newer than the NDK's vulkan_core.h, so a
# pinned Vulkan-Headers is used. Point BO1_VULKAN_HEADERS_DIR at a local checkout's include/ to build offline.
set(BO1_VULKAN_HEADERS_DIR "" CACHE PATH "Directory containing vulkan/vulkan.h (Vulkan-Headers/include)")
if(NOT BO1_VULKAN_HEADERS_DIR)
    include(FetchContent)
    FetchContent_Declare(vulkan_headers
        GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
        GIT_TAG v1.4.372
        GIT_SHALLOW TRUE)
    FetchContent_GetProperties(vulkan_headers)
    if(NOT vulkan_headers_POPULATED)
        FetchContent_Populate(vulkan_headers)
    endif()
    set(BO1_VULKAN_HEADERS_DIR "${vulkan_headers_SOURCE_DIR}/include")
endif()

# DXVK-native's Windows headers: the base types (DWORD, HANDLE, GUID, IUnknown...) of the Win32 layer in
# bo1/win32 and android/compat, the same ones the engine and the DXVK d3d9 library are built with.
set(BO1_DXVK_DIR "" CACHE PATH "Checkout of doitsujin/dxvk (only include/native is used)")
if(NOT BO1_DXVK_DIR)
    include(FetchContent)
    FetchContent_Declare(dxvk_headers
        GIT_REPOSITORY https://github.com/doitsujin/dxvk.git
        GIT_TAG 104cf5c72298db77b12e86bb5159b1b6c077c1dc
        GIT_SUBMODULES "include/native/directx")
    FetchContent_GetProperties(dxvk_headers)
    if(NOT dxvk_headers_POPULATED)
        FetchContent_Populate(dxvk_headers)
    endif()
    set(BO1_DXVK_DIR "${dxvk_headers_SOURCE_DIR}")
endif()

set(BO1_REPO ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)

# Engine sources shared with the app (the 64-bit pointer scheme of the asset loader).
set(BO1_ENGINE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../src)

add_library(bo1port SHARED
    jni_bridge.cpp
    engine_entry.cpp
    bo1/log.cpp
    bo1/frame_pacer.cpp
    bo1/shader_cache.cpp
    bo1/touch_input.cpp
    bo1/gamepad_map.cpp
    bo1/game_fs.cpp
    bo1/gpu_probe.cpp
    bo1/ff_inspect.cpp
    bo1/memory_check.cpp
    bo1/low_window.cpp
    ${BO1_ENGINE_SRC}/universal/ptr32_arena.cpp)

# The Win32/MSVC-CRT replacement the engine links against. Its own target: android/compat shadows system header
# names, which the rest of the app must not see.
add_library(bo1win32 OBJECT
    bo1/win32/sync.cpp
    bo1/win32/threads.cpp
    bo1/win32/files.cpp
    bo1/win32/paths.cpp
    bo1/win32/system.cpp
    bo1/win32/net.cpp
    bo1/win32/crt.cpp
    bo1/win32/xinput.cpp
    bo1/win32/window.cpp
    bo1/win32/audio_unavailable.cpp
    bo1/win32/wrap.cpp)  # active only in a library linked with --wrap=fopen,remove,rename (the engine's)
target_include_directories(bo1win32 PRIVATE
    ${BO1_REPO}/android/compat
    ${BO1_DXVK_DIR}/include/native/windows
    ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(bo1win32 PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fvisibility=hidden
    -fsigned-char -fms-extensions -fms-volatile)
target_link_libraries(bo1port PRIVATE bo1win32)

target_include_directories(bo1port PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${BO1_ENGINE_SRC}/universal)
# Before the sysroot so they win over the NDK copy.
target_include_directories(bo1port BEFORE PRIVATE ${BO1_VULKAN_HEADERS_DIR})

target_compile_options(bo1port PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fvisibility=hidden -fsigned-char)
# Android 15 devices can use 16 KiB pages; the Dimensity 8400 phones ship 4 KiB, but this keeps the library loadable on both.
target_link_options(bo1port PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
target_link_libraries(bo1port PRIVATE log android EGL GLESv3 z dl)

# Loaded only by the low-memory check, the way the engine library would be.
add_library(bo1probe SHARED bo1/probe_lib.cpp)
target_link_options(bo1probe PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
