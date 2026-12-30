cmake_minimum_required(VERSION 3.20)
project(ps4_boot_compile C CXX ASM)
include(${PS4_KIT}/ps4-kit.cmake)
set(root ${CMAKE_CURRENT_LIST_DIR}/../../..)

# Compile-only asset-free verification of Bully SE's PS4 platform layer and
# ffmpeg-xenia decoder. Real game links consume private XenonRecomp output.
add_library(bully_ps4_boot_compile OBJECT
    ${root}/runtime/ps4/boot_main.cpp
    ${root}/runtime/ps4/input_ps4.cpp
    ${root}/runtime/ps4/audio_ps4.cpp
    ${root}/runtime/ps4/log_ps4.cpp
    ${root}/runtime/ps4/crash_ps4.cpp
    ${root}/runtime/ps4/steam_unavailable.cpp
    ${root}/runtime/ps4/platform_ps4.cpp
    ${root}/runtime/ps4/guest_memory_ps4.cpp
    ${root}/runtime/gpu/memory_watch.cpp)
target_compile_features(bully_ps4_boot_compile PRIVATE cxx_std_20)
target_compile_definitions(bully_ps4_boot_compile PRIVATE
    BULLY_TITLE=1 MW3_TITLE=1 MW3_PS4_BOOT=1 MW2_DIAGNOSTICS=0)
target_include_directories(bully_ps4_boot_compile PRIVATE
    ${root}/runtime ${root}/tests/ps4/fake-bully ${PS4_KIT}/runtime)

# Compile the enabled hook bodies with the Orbis toolchain. Only the
# generated guest ABI is replaced, as in the Linux regression test.
add_library(bully_ps4_hooks_compile OBJECT ${root}/runtime/bully_hooks.cpp)
target_compile_features(bully_ps4_hooks_compile PRIVATE cxx_std_20)
target_compile_definitions(bully_ps4_hooks_compile PRIVATE
    BULLY_TITLE=1 MW3_TITLE=1 MW3_PS4_BOOT=1 BULLY_PS4_BOOT=1
    BULLY_USE_GUEST_HOOKS=1 BULLY_PS4_RENDER=1 MW2_DIAGNOSTICS=0)
target_include_directories(bully_ps4_hooks_compile PRIVATE
    ${root}/runtime ${root}/tests/ps4/fake-bully ${root}/tests/ps4/fake-recomp ${PS4_KIT}/runtime)

add_library(bully_ps4_render_boot_compile OBJECT
    ${root}/runtime/ps4/boot_main.cpp)
target_compile_features(bully_ps4_render_boot_compile PRIVATE cxx_std_20)
target_compile_definitions(bully_ps4_render_boot_compile PRIVATE
    BULLY_TITLE=1 MW3_TITLE=1 MW3_PS4_BOOT=1 MW3_PS4_RENDER=1 MW2_DIAGNOSTICS=0)
target_include_directories(bully_ps4_render_boot_compile PRIVATE
    ${root}/runtime ${root}/tests/ps4/fake-bully ${PS4_KIT}/runtime)

add_subdirectory(${root}/third_party/ffmpeg-xenia ${CMAKE_CURRENT_BINARY_DIR}/ffmpeg-xenia)
