# Bully: Scholarship Edition (Xbox 360) -> PS4
cmake_minimum_required(VERSION 3.20)
project(bully_se_ps4 LANGUAGES CXX)

# PS4 cross-build target: real locally generated PPC code + shared runtime + ps4-kit.
option(BULLY_PS4_BOOT "Build the PS4 Bully SE guest boot executable" OFF)
if(BULLY_PS4_BOOT)
    enable_language(C ASM)
    include(cmake/ps4-boot.cmake)
    return()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BULLY_TESTS_ONLY "Configure only asset-free host regression tests" ON)
include(CTest)
enable_testing()

if(BUILD_TESTING)
    find_package(Threads REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    add_executable(ps4-signal-context-test tests/ps4/signal_context_test.cpp)
    target_include_directories(ps4-signal-context-test PRIVATE "${CMAKE_SOURCE_DIR}/runtime")
    add_test(NAME ps4-signal-context-test COMMAND ps4-signal-context-test)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(ps4-guest-memory-bully-test
            tests/ps4/guest_memory_ps4_test.cpp
            runtime/ps4/guest_memory_ps4.cpp)
        target_include_directories(ps4-guest-memory-bully-test PRIVATE
            "${CMAKE_SOURCE_DIR}/tests/ps4/fake-bully"
            "${CMAKE_SOURCE_DIR}/runtime")
        target_compile_definitions(ps4-guest-memory-bully-test PRIVATE
            BULLY_TITLE=1 MW3_TITLE=1 MW2_NO_LOGGING=1)
        target_link_libraries(ps4-guest-memory-bully-test PRIVATE Threads::Threads)
        add_test(NAME ps4-guest-memory-bully-test COMMAND ps4-guest-memory-bully-test)
        set_tests_properties(ps4-guest-memory-bully-test PROPERTIES TIMEOUT 60)
    endif()

    add_executable(ps4-title-gate-bully-test tests/ps4/title_gate_test.cpp)
    target_include_directories(ps4-title-gate-bully-test PRIVATE "${CMAKE_SOURCE_DIR}/runtime")
    target_compile_definitions(ps4-title-gate-bully-test PRIVATE
        BULLY_TITLE=1 MW3_TITLE=1 BULLY_PS4_BOOT=1 MW3_PS4_BOOT=1)
    add_test(NAME ps4-title-gate-bully-test COMMAND ps4-title-gate-bully-test)

    foreach(unit frame_rate frame_rate_limit memory_policy input_mapping audio_conversion perf_timing visual_mode iso_extract rect_list edram_clear bully_scene)
        if(EXISTS "${CMAKE_SOURCE_DIR}/tests/ps4/${unit}_test.cpp")
            add_executable(ps4-${unit}-test "tests/ps4/${unit}_test.cpp")
            target_include_directories(ps4-${unit}-test PRIVATE "${CMAKE_SOURCE_DIR}/runtime")
            target_compile_definitions(ps4-${unit}-test PRIVATE BULLY_TITLE=1 MW3_TITLE=1 MW3_PS4_BOOT=1)
            add_test(NAME ps4-${unit}-test COMMAND ps4-${unit}-test)
        endif()
    endforeach()

    if(EXISTS "${CMAKE_SOURCE_DIR}/tests/texture_volume_test.cpp")
        add_executable(texture-volume-test
            tests/texture_volume_test.cpp
            runtime/gpu/texture.cpp)
        target_include_directories(texture-volume-test PRIVATE "${CMAKE_SOURCE_DIR}/runtime")
        add_test(NAME texture-volume-test COMMAND texture-volume-test)
    endif()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(dir-cache-test tests/ps4/dir_cache_test.cpp)
        target_include_directories(dir-cache-test PRIVATE "${CMAKE_SOURCE_DIR}/runtime")
        add_test(NAME dir-cache-test COMMAND dir-cache-test)

        # The guest hooks, against a stand-in for the generated recompiler header.
        add_executable(bully-hooks-test tests/ps4/bully_hooks_test.cpp runtime/bully_hooks.cpp
            runtime/ps4/guest_memory_ps4.cpp)
        target_include_directories(bully-hooks-test PRIVATE
            "${CMAKE_SOURCE_DIR}/tests/ps4/fake-recomp"
            "${CMAKE_SOURCE_DIR}/tests/ps4/fake-bully"
            "${CMAKE_SOURCE_DIR}/runtime")
        target_compile_definitions(bully-hooks-test PRIVATE
            BULLY_TITLE=1 BULLY_USE_GUEST_HOOKS=1 MW3_PS4_BOOT=1 MW2_NO_LOGGING=1)
        add_test(NAME bully-hooks-test COMMAND bully-hooks-test)

        # Compile only: a type error in the file layer fails here, not in a
        # private game build.
        add_library(bully-files-compile-check OBJECT runtime/kernel/files.cpp)
        target_include_directories(bully-files-compile-check PRIVATE
            "${CMAKE_SOURCE_DIR}/tests/ps4/fake-recomp"
            "${CMAKE_SOURCE_DIR}/tests/ps4/fake-bully"
            "${CMAKE_SOURCE_DIR}/runtime")
        target_compile_definitions(bully-files-compile-check PRIVATE BULLY_TITLE=1 MW3_TITLE=1)
    endif()

    add_test(NAME bully-tools-test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/test_bully_tools.py")
endif()

if(BULLY_TESTS_ONLY)
    return()
endif()
