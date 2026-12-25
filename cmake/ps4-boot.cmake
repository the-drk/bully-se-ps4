# PS4 target for Bully: Scholarship Edition (Xbox 360 NTSC-U, Title ID 5454081A).
# Uses locally generated XenonRecomp PPC output + shared runtime + ps4-kit.
# Never commit game binaries, ISOs, or generated PPC C++ sources.

if(NOT CMAKE_CROSSCOMPILING OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    message(FATAL_ERROR "BULLY_PS4_BOOT requires the ps4-kit cross toolchain")
endif()
if(NOT EXISTS "${PS4_KIT}/ps4-kit.cmake")
    message(FATAL_ERROR "Set PS4_KIT to the pinned ps4-kit checkout")
endif()

set(BULLY_PPC_DIR "" CACHE PATH "Private generated XenonRecomp PPC directory (ppc_bully)")
set(BULLY_XEX "" CACHE FILEPATH "Private Bully SE default.xex used to generate the PPC tree")
set(BULLY_SIMDE "" CACHE PATH "SIMDe checkout or include root")
option(BULLY_PS4_RENDER "Enable RADV/VideoOut game rendering" OFF)
option(BULLY_USE_GUEST_HOOKS "Enable Bully guest function hooks after Phase 1 verification" OFF)

foreach(input ppc_config.h ppc_context.h ppc_recomp_shared.h ppc_func_mapping.cpp kernel_imports.txt)
    if(NOT EXISTS "${BULLY_PPC_DIR}/${input}")
        message(FATAL_ERROR "Missing ${BULLY_PPC_DIR}/${input}; run tools/recomp_bully.sh first")
    endif()
endforeach()
if(NOT EXISTS "${BULLY_XEX}")
    message(FATAL_ERROR "BULLY_XEX must point to your legal Bully SE default.xex")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/check_bully_xex.py" "${BULLY_XEX}"
    RESULT_VARIABLE checked)
if(NOT checked EQUAL 0)
    message(FATAL_ERROR "Bully SE XEX2 validation failed")
endif()

if(EXISTS "${BULLY_SIMDE}/simde-common.h")
    set(simde_headers "${BULLY_SIMDE}")
elseif(EXISTS "${BULLY_SIMDE}/simde/simde-common.h")
    set(simde_headers "${BULLY_SIMDE}/simde")
else()
    message(FATAL_ERROR "BULLY_SIMDE must contain simde-common.h or simde/simde-common.h")
endif()

include("${PS4_KIT}/ps4-kit.cmake")

set(PS4_TARGET bully_ps4_boot)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Keep MW3_TITLE=1 so shared generic runtime blocks inherited from mw3-recomp /
# waw-ps4 remain active. BULLY_PS4_BOOT is the explicit package contract;
# MW3_PS4_BOOT remains a compatibility define for shared runtime instrumentation.
# BULLY_TITLE=1 selects Bully SE paths, Title ID 5454081A, Gamebryo defaults,
# and disables all MW3/WaW guest-address hooks.
add_compile_definitions(BULLY_TITLE=1 MW3_TITLE=1 MW2_DIAGNOSTICS=0 MW2_TRACE_INDIRECT=1)
# Stall report: when no file opens for ten seconds, log each blocked guest wait
# (kernel::ReportWaits). Costs a little per wait; set OFF to build without it.
option(BULLY_PS4_WAIT_REPORT "Log blocked guest waits when the boot stalls" ON)
if(BULLY_PS4_WAIT_REPORT)
    add_compile_definitions(MW2_WAIT_REPORT=1)
endif()
add_compile_options(-march=btver2 -fwrapv -fno-omit-frame-pointer)

file(GLOB ppc_sources CONFIGURE_DEPENDS "${BULLY_PPC_DIR}/ppc_recomp.*.cpp")
if(NOT ppc_sources)
    message(FATAL_ERROR "No generated PPC translation units in ${BULLY_PPC_DIR}")
endif()

add_library(ppc_recomp STATIC ${ppc_sources} "${BULLY_PPC_DIR}/ppc_func_mapping.cpp")
target_include_directories(ppc_recomp PUBLIC "${BULLY_PPC_DIR}" "${BULLY_SIMDE}" "${simde_headers}")
target_compile_options(ppc_recomp PRIVATE -w -include "${CMAKE_SOURCE_DIR}/runtime/mmio_hook.h")

file(GLOB sources CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/runtime/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/kernel/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/gpu/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/gpu/vulkan/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/apu/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/install/*.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/online/*.cpp")

# Exclude IW/CoD D3D9 hook file and desktop-only implementations.
list(REMOVE_ITEM sources
    "${CMAKE_SOURCE_DIR}/runtime/gpu/d3d_hooks.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/engine_log.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/platform.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/guest_memory.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/crash.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/online/steam.cpp")

list(APPEND sources
    "${CMAKE_SOURCE_DIR}/runtime/ps4/platform_ps4.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/guest_memory_ps4.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/crash_ps4.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/steam_unavailable.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/log_ps4.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/input_ps4.cpp"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/audio_ps4.cpp")

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")
set(boot_stubs "${CMAKE_BINARY_DIR}/generated/stubs_generated.cpp")
file(GLOB kernel_handlers CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/runtime/kernel/*.cpp")
add_custom_command(OUTPUT "${boot_stubs}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gen_kernel_stubs.py"
        --imports "${BULLY_PPC_DIR}/kernel_imports.txt" --output "${boot_stubs}"
    DEPENDS "${BULLY_PPC_DIR}/kernel_imports.txt" ${kernel_handlers}
        "${CMAKE_SOURCE_DIR}/tools/gen_kernel_stubs.py" "${CMAKE_SOURCE_DIR}/tools/title.py"
    VERBATIM)

add_executable(${PS4_TARGET}
    ${sources}
    "${CMAKE_SOURCE_DIR}/launcher/disc.cpp"
    "${boot_stubs}"
    "${CMAKE_SOURCE_DIR}/runtime/ps4/boot_main.cpp")

file(SHA256 "${BULLY_XEX}" xex_hash)
target_compile_definitions(${PS4_TARGET} PRIVATE
    BULLY_PS4_BOOT=1
    MW3_PS4_BOOT=1
    MW2_XEX_SHA256_SP="${xex_hash}"
    MW2_XEX_SHA256_MP="unused-bully-single-executable"
    MW2_DISC_SHA256_SP="${xex_hash}"
    MW2_DISC_SHA256_MP="unused-bully-single-executable"
    MW2_RELEASE_TAG=""
    MW2_SHADER_BUILD="ps4-bully-bringup")
if(BULLY_USE_GUEST_HOOKS)
    target_compile_definitions(${PS4_TARGET} PRIVATE BULLY_USE_GUEST_HOOKS=1)
endif()

file(WRITE "${CMAKE_BINARY_DIR}/generated/playlists_data.h"
    "static const unsigned char kPlaylists[] = {0};\nstatic constexpr unsigned kPlaylistsSize = 1;\n")
target_include_directories(${PS4_TARGET} PRIVATE
    "${CMAKE_SOURCE_DIR}/runtime"
    "${CMAKE_BINARY_DIR}/generated")

find_path(BULLY_PS4_VULKAN_HEADERS vulkan/vulkan.h
    HINTS "${PS4_SYSROOT}/include" "${PS4_MESA_SRC}/include")
if(NOT BULLY_PS4_VULKAN_HEADERS)
    message(FATAL_ERROR "Install Vulkan headers in PS4_SYSROOT/include (no host Vulkan library needed)")
endif()
target_include_directories(${PS4_TARGET} PRIVATE "${BULLY_PS4_VULKAN_HEADERS}")

target_link_libraries(${PS4_TARGET} PRIVATE ppc_recomp)
add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/ffmpeg-xenia" "${CMAKE_BINARY_DIR}/ffmpeg-xenia")
target_link_libraries(${PS4_TARGET} PRIVATE ffmpeg_xma)
target_link_libraries(${PS4_TARGET} PRIVATE ScePad SceUserService SceAudioOut)
ps4_kit_app(${PS4_TARGET})

if(BULLY_PS4_RENDER)
    target_compile_definitions(${PS4_TARGET} PRIVATE BULLY_PS4_RENDER=1 MW2_HAVE_VULKAN=1 MW2_VULKAN_DYNAMIC=1 MW3_PS4_RENDER=1)
    target_compile_options(${PS4_TARGET} PRIVATE -include "${CMAKE_SOURCE_DIR}/runtime/gpu/vulkan/loader.h")
    ps4_kit_link_mesa(${PS4_TARGET})
endif()

foreach(fn getaddrinfo open close stat lstat mkdir rmdir unlink rename access getcwd chdir fchdir
    fstatat openat unlinkat fchmodat utimensat realpath readlink statvfs fstatvfs)
    target_link_options(${PS4_TARGET} PRIVATE "--undefined=${fn}")
endforeach()
