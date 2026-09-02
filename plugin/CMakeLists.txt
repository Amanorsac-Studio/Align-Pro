# AlignPro JUCE plugin. Formats: VST3 + Standalone everywhere; AU on macOS; AAX/ARA when SDKs given.
set(ALIGNPRO_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND ALIGNPRO_FORMATS AU)
endif()

set(ALIGNPRO_ARA_ARGS)
if(ALIGNPRO_ARA_SDK_DIR AND EXISTS "${ALIGNPRO_ARA_SDK_DIR}")
    juce_set_ara_sdk_path("${ALIGNPRO_ARA_SDK_DIR}")
    set(ALIGNPRO_ARA_ARGS IS_ARA_EFFECT TRUE)
    message(STATUS "AlignPro: ARA2 enabled (${ALIGNPRO_ARA_SDK_DIR})")
endif()

juce_add_plugin(AlignPro
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "Drum Align"
    PLUGIN_MANUFACTURER_CODE Dral
    PLUGIN_CODE Algn
    FORMATS ${ALIGNPRO_FORMATS}
    PRODUCT_NAME "AlignPro"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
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

target_compile_definitions(AlignPro PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(AlignPro
    PRIVATE
        alignpro::dsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
