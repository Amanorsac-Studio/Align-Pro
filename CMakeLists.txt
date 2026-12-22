cmake_minimum_required(VERSION 3.22)

# Must be set before project(): one universal binary for Apple Silicon and Intel, matching
# SecondOut (Amanorsac Studio/Security/05_AMANORSAC_MACOS_SIGNING_STANDARD.md).
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
endif()

project(AlignPro VERSION 1.1.0 LANGUAGES C CXX)

# Static C++ runtime: the plug-in must load on a PC without the Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(ALIGNPRO_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" ON)
option(ALIGNPRO_BUILD_TESTS  "Build the unit/acceptance tests"            ON)
option(ALIGNPRO_BUILD_TOOLS  "Build the aligncli console harness"         ON)
# Local pre-catalog testing only: AlignPro has no app id in the Amanorsac license server's
# catalog yet (Security/AmanorsacLicenseIntegrationStandard.md section 10), so no real key can be
# issued. This forces isLicensed() true at compile time instead of touching the real license
# client, and renames the product so a build like this is never mistaken for a shippable one -
# see plugin/CMakeLists.txt. Default OFF; CI never sets it.
option(ALIGNPRO_TEST_BUILD_NO_LICENSE "Force-licensed local test build - never distribute" OFF)
set(ALIGNPRO_JUCE_DIR "C:/JUCE" CACHE PATH "Path to a JUCE 8/9 checkout")
set(ALIGNPRO_ARA_SDK_DIR "" CACHE PATH "Optional path to the ARA SDK (enables ARA2 build)")

if(MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
endif()

# Pure DSP library (no JUCE dependency)
add_subdirectory(dsp)

if(ALIGNPRO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ALIGNPRO_BUILD_TOOLS)
    add_subdirectory(tools/aligncli)
    add_subdirectory(tools/benchengine)
endif()

if(ALIGNPRO_BUILD_PLUGIN)
    if(NOT EXISTS "${ALIGNPRO_JUCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "JUCE not found at ${ALIGNPRO_JUCE_DIR}; set -DALIGNPRO_JUCE_DIR=...")
    endif()
    add_subdirectory(${ALIGNPRO_JUCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
    add_subdirectory(plugin)
    if(ALIGNPRO_BUILD_TOOLS)
        add_subdirectory(tools/vst3check)
        add_subdirectory(tools/sessionbus_test)
    endif()
endif()
