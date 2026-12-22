cmake_minimum_required(VERSION 3.22)
project(bo1port LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Optional: a Vulkan-Headers checkout matching tools/android/gen_vk_requirements.py output (the NDK's own headers can be
# older than the structures DXVK's profile lists).
set(BO1_VULKAN_HEADERS_DIR "" CACHE PATH "Directory containing vulkan/vulkan.h (Vulkan-Headers/include)")

add_library(bo1port SHARED
    jni_bridge.cpp
    engine_entry.cpp
    bo1/log.cpp
    bo1/frame_pacer.cpp
    bo1/shader_cache.cpp
    bo1/touch_input.cpp
    bo1/gamepad_map.cpp
    bo1/game_fs.cpp
    bo1/gpu_probe.cpp)

target_include_directories(bo1port PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(BO1_VULKAN_HEADERS_DIR)
    # Before the sysroot so they win over the NDK copy.
    target_include_directories(bo1port BEFORE PRIVATE ${BO1_VULKAN_HEADERS_DIR})
endif()

target_compile_options(bo1port PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fvisibility=hidden -fsigned-char)
# Android 15 devices can use 16 KiB pages; the Dimensity 8400 phones ship 4 KiB, but this keeps the library loadable on both.
target_link_options(bo1port PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
target_link_libraries(bo1port PRIVATE log android EGL GLESv3 dl)
