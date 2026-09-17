# AlignPro JUCE plugin. Formats: VST3 + Standalone everywhere; AU on macOS; AAX/ARA when SDKs given.
set(ALIGNPRO_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND ALIGNPRO_FORMATS AU)
endif()

set(ALIGNPRO_ARA_ARGS)
if(ALIGNPRO_ARA_SDK_DIR)
    if(NOT EXISTS "${ALIGNPRO_ARA_SDK_DIR}/ARA_API/ARAInterface.h")
        message(FATAL_ERROR "AlignPro: ALIGNPRO_ARA_SDK_DIR=${ALIGNPRO_ARA_SDK_DIR} is not an ARA SDK checkout "
                            "(ARA_API/ARAInterface.h missing). Fix the path or pass an empty value to build without ARA.")
    endif()
    juce_set_ara_sdk_path("${ALIGNPRO_ARA_SDK_DIR}")
    set(ALIGNPRO_ARA_ARGS IS_ARA_EFFECT TRUE)
    message(STATUS "AlignPro: ARA2 enabled (${ALIGNPRO_ARA_SDK_DIR})")
else()
    message(STATUS "AlignPro: ARA2 disabled (ALIGNPRO_ARA_SDK_DIR not set)")
endif()

# Local pre-catalog testing (ALIGNPRO_TEST_BUILD_NO_LICENSE, see root CMakeLists.txt): a distinct
# PLUGIN_CODE/BUNDLE_ID/PRODUCT_NAME so this build gets its own VST3/AU identity, installs
# alongside a real AlignPro without colliding, and can never be mistaken for the shipping product
# in a DAW's plugin list.
if(ALIGNPRO_TEST_BUILD_NO_LICENSE)
    set(ALIGNPRO_PRODUCT_NAME "AlignPro TestBuild Unlicensed")
    set(ALIGNPRO_BUNDLE_ID "com.amanorsac.alignpro.testbuild")
    set(ALIGNPRO_PLUGIN_CODE Algt)
    message(WARNING "AlignPro: TEST BUILD with license enforcement DISABLED - local use only, never distribute")
else()
    set(ALIGNPRO_PRODUCT_NAME "AlignPro")
    set(ALIGNPRO_BUNDLE_ID "com.amanorsac.alignpro")
    set(ALIGNPRO_PLUGIN_CODE Algn)
endif()

juce_add_plugin(AlignPro
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "Amanorsac Studio"
    # Matches the identifier registered with Apple (Security/05_AMANORSAC_MACOS_SIGNING_STANDARD.md).
    BUNDLE_ID "${ALIGNPRO_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE Amst
    PLUGIN_CODE ${ALIGNPRO_PLUGIN_CODE}
    FORMATS ${ALIGNPRO_FORMATS}
    PRODUCT_NAME "${ALIGNPRO_PRODUCT_NAME}"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    # Required for notarisation; no effect on Windows.
    HARDENED_RUNTIME_ENABLED TRUE
    # The Standalone opens a real audio input for testing outside a DAW; under the hardened
    # runtime the entitlement is required in addition to the usage text or macOS kills the
    # process on first access instead of prompting (same pattern as SecondOut's CMakeLists.txt).
    HARDENED_RUNTIME_OPTIONS "com.apple.security.device.audio-input"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "AlignPro's standalone app needs audio input to analyse and align microphones."
    VST3_CATEGORIES Fx Tools
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    ${ALIGNPRO_ARA_ARGS})

file(GLOB_RECURSE ALIGNPRO_PLUGIN_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp
     ${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h)
if(NOT ALIGNPRO_ARA_ARGS)
    list(FILTER ALIGNPRO_PLUGIN_SOURCES EXCLUDE REGEX ".*/Source/ara/.*")
endif()
target_sources(AlignPro PRIVATE ${ALIGNPRO_PLUGIN_SOURCES})
target_include_directories(AlignPro PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)

if(ALIGNPRO_TEST_BUILD_NO_LICENSE)
    set(ALIGNPRO_FORCE_LICENSED_VALUE 1)
else()
    set(ALIGNPRO_FORCE_LICENSED_VALUE 0)
endif()

target_compile_definitions(AlignPro PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    # Always defined (0 or 1) so call sites use a plain #if, not #ifdef. See PluginProcessor.cpp
    # (render()) and PluginEditor.cpp (updateLicenseGateVisibility()) for the two places this is
    # read; LicenseClient/LicenseCrypto/LicenseKeys themselves are never touched by this flag.
    ALIGNPRO_FORCE_LICENSED=${ALIGNPRO_FORCE_LICENSED_VALUE})

target_link_libraries(AlignPro
    PRIVATE
        alignpro::dsp
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_cryptography   # juce::SHA256, used to verify signed license/activation proofs
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
