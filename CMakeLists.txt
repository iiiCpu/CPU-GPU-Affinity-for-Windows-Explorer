cmake_minimum_required(VERSION 3.21)
project(DeviceAffinity VERSION 1.0.0 LANGUAGES C CXX)

# Test executables and the integration probe are debug-only. The build script enables this
# option for Debug; Release configurations do not build or stage them.
option(DA_BUILD_TESTS "Build debug-only test and probe targets" OFF)

# CMake 3.21+ maps C++20 to /std:c++20 on MSVC 19.29.30129 and newer
# (Visual Studio 2019 16.11 and Visual Studio 2022). Earlier MSVC releases only
# expose draft C++20 through /std:c++latest and are not supported.
if(MSVC AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.29.30129)
    message(FATAL_ERROR
        "DeviceAffinity requires MSVC 19.29.30129 or newer for C++20. "
        "Use Visual Studio 2019 16.11+ or Visual Studio 2022.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/utf-8 /permissive- /W4 /MP /Zc:__cplusplus /EHsc)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
endif()
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)

# ---------------------------------------------------------------------------------------------
# Architecture-dependent names. The x64 build produces the main tools plus the 64-bit hook DLL;
# the Win32 build produces DeviceAffinityLauncher32.exe and the 32-bit hook DLL that the x64
# launcher delegates to for x86 targets with a thread limit. AffinityProbe32.exe is Debug-only.
# ---------------------------------------------------------------------------------------------
set(DA_LAUNCHER32_NAME "DeviceAffinityLauncher32.exe")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(DA_IS_X64 ON)
    set(DA_HOOK_NAME "DeviceAffinityHook64")
    set(DA_HOOK_ARCH "x64")
    set(DA_LAUNCHER_OUTPUT_NAME "DeviceAffinityLauncher")
    set(DA_PROBE_OUTPUT_NAME "AffinityProbe")
else()
    set(DA_IS_X64 OFF)
    set(DA_HOOK_NAME "DeviceAffinityHook32")
    set(DA_HOOK_ARCH "x86")
    set(DA_LAUNCHER_OUTPUT_NAME "DeviceAffinityLauncher32")
    set(DA_PROBE_OUTPUT_NAME "AffinityProbe32")
endif()

configure_file(src/common/da_config.h.in "${CMAKE_BINARY_DIR}/generated/da_config.h" @ONLY)

set(DA_OUT_DIR "${CMAKE_BINARY_DIR}/out/$<CONFIG>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${DA_OUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${DA_OUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")

# ---------------------------------------------------------------------------------------------
# Core static library (shared by the launcher, the agent, the shell extension, the page and tests)
# ---------------------------------------------------------------------------------------------
add_library(device_affinity_core STATIC
    src/common/Console.cpp
    src/common/EnvBlock.cpp
    src/common/Log.cpp
    src/common/Localization.cpp
    src/common/LocalizationWin32.cpp
    src/common/Registry.cpp
    src/common/StringUtil.cpp
    src/common/ErrorText.cpp
    src/core/Affinity.cpp
    src/core/Capabilities.cpp
    src/core/CpuTopology.cpp
    src/core/Gpu.cpp
    src/core/GpuPreferences.cpp
    src/core/PathUtil.cpp
    src/core/ProcessAffinity.cpp
    src/core/Settings.cpp
)
target_include_directories(device_affinity_core PUBLIC
    "${CMAKE_SOURCE_DIR}/src/common"
    "${CMAKE_SOURCE_DIR}/src/core"
    "${CMAKE_BINARY_DIR}/generated"
)
target_link_libraries(device_affinity_core PUBLIC advapi32 dxgi user32 comctl32)

# ---------------------------------------------------------------------------------------------
# Hook DLL (MinHook submodule under third_party/minhook, BSD-2-Clause)
# ---------------------------------------------------------------------------------------------
set(MINHOOK_DIR "${CMAKE_SOURCE_DIR}/third_party/minhook")
set(MINHOOK_SOURCES
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde32.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
if(MSVC)
    set_source_files_properties(${MINHOOK_SOURCES} PROPERTIES COMPILE_OPTIONS "/W3;/wd4206;/wd4201;/wd4310")
endif()
add_library(da_hook SHARED
    src/hook/HookMain.cpp
    src/common/Log.cpp
    src/common/StringUtil.cpp
    ${MINHOOK_SOURCES}
)
set_target_properties(da_hook PROPERTIES OUTPUT_NAME "${DA_HOOK_NAME}" PREFIX "")
target_include_directories(da_hook PRIVATE
    "${CMAKE_SOURCE_DIR}/src/common"
    "${CMAKE_SOURCE_DIR}/src/core"
    "${MINHOOK_DIR}/include"
    "${MINHOOK_DIR}/src"
)
target_link_libraries(da_hook PRIVATE kernel32)

# ---------------------------------------------------------------------------------------------
# Launcher (x64: DeviceAffinityLauncher.exe, x86 build: DeviceAffinityLauncher32.exe)
# ---------------------------------------------------------------------------------------------
add_executable(da_launcher WIN32
    src/launcher/LauncherMain.cpp
    src/launcher/LaunchOptions.cpp
)
set_target_properties(da_launcher PROPERTIES OUTPUT_NAME "${DA_LAUNCHER_OUTPUT_NAME}" PREFIX "")
target_link_libraries(da_launcher PRIVATE device_affinity_core shell32 ole32)

# ---------------------------------------------------------------------------------------------
# Background agent
# ---------------------------------------------------------------------------------------------
if(DA_IS_X64)
    add_executable(da_agent WIN32 src/agent/AgentMain.cpp)
    set_target_properties(da_agent PROPERTIES OUTPUT_NAME "DeviceAffinityAgent" PREFIX "")
    target_link_libraries(da_agent PRIVATE device_affinity_core)
endif()

# ---------------------------------------------------------------------------------------------
# Probe helper used by integration tests (Debug only, never part of a default Release build)
# ---------------------------------------------------------------------------------------------
if(DA_BUILD_TESTS)
    add_executable(da_probe EXCLUDE_FROM_ALL WIN32
        src/probe/ProbeMain.cpp
        src/common/Console.cpp
        src/common/Localization.cpp
        src/common/StringUtil.cpp
    )
    set_target_properties(da_probe PROPERTIES OUTPUT_NAME "${DA_PROBE_OUTPUT_NAME}" PREFIX "")
    target_include_directories(da_probe PRIVATE "${CMAKE_SOURCE_DIR}/src/common")
    target_link_libraries(da_probe PRIVATE user32)
endif()

# ---------------------------------------------------------------------------------------------
# Property page, shell extension and preview host (x64 only)
# ---------------------------------------------------------------------------------------------
if(DA_IS_X64)
    add_library(device_affinity_page STATIC
        src/shell/CpuView.cpp
        src/shell/PropertyPage.cpp
    )
    target_include_directories(device_affinity_page PUBLIC "${CMAKE_SOURCE_DIR}/src/shell")
    target_link_libraries(device_affinity_page PUBLIC device_affinity_core comctl32 user32)

    add_library(da_shell SHARED
        src/shell/ShellDll.cpp
        src/shell/ShellExt.cpp
        src/shell/shell.rc
        src/shell/shell.def
    )
    set_target_properties(da_shell PROPERTIES OUTPUT_NAME "DeviceAffinityShell" PREFIX "")
    target_include_directories(da_shell PRIVATE "${CMAKE_SOURCE_DIR}/src/shell")
    target_link_libraries(da_shell PRIVATE device_affinity_page comctl32 ole32 shell32 user32 advapi32)

    add_executable(da_preview WIN32
        src/preview/PreviewMain.cpp
        src/shell/shell.rc
    )
    set_target_properties(da_preview PROPERTIES OUTPUT_NAME "DeviceAffinityPagePreview" PREFIX "")
    target_include_directories(da_preview PRIVATE "${CMAKE_SOURCE_DIR}/src/shell")
    target_link_libraries(da_preview PRIVATE device_affinity_page comctl32 shell32)
endif()

# ---------------------------------------------------------------------------------------------
# Unit tests and shell smoke tests (Debug only, x64 only). EXCLUDE_FROM_ALL also protects
# Release builds when an existing multi-config build tree has DA_BUILD_TESTS enabled.
# ---------------------------------------------------------------------------------------------
if(DA_BUILD_TESTS AND NOT DA_IS_X64)
    add_executable(affinity_width_tests EXCLUDE_FROM_ALL tests/AffinityWidthTests.cpp)
    target_link_libraries(affinity_width_tests PRIVATE device_affinity_core)
endif()

if(DA_BUILD_TESTS AND DA_IS_X64)
    add_executable(device_affinity_tests EXCLUDE_FROM_ALL
        tests/TestMain.cpp
        src/launcher/LaunchOptions.cpp
    )
    target_include_directories(device_affinity_tests PRIVATE
        "${CMAKE_SOURCE_DIR}/src/launcher"
        "${CMAKE_SOURCE_DIR}/src/preview"
    )
    target_link_libraries(device_affinity_tests PRIVATE device_affinity_core shell32 ole32)

    add_executable(shell_smoke_tests EXCLUDE_FROM_ALL
        tests/ShellSmokeTests.cpp
        src/shell/shell.rc
    )
    set_target_properties(shell_smoke_tests PROPERTIES OUTPUT_NAME "shell_smoke_tests")
    target_include_directories(shell_smoke_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/shell")
    target_link_libraries(shell_smoke_tests PRIVATE device_affinity_page ole32 shell32 uuid)
    add_dependencies(shell_smoke_tests da_shell da_probe)
endif()
