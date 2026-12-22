# sessionbus_test: in-process stress test of the plugin's shared code (SessionBus + six
# AlignProProcessor instances + editor), see docs/STABILITY.md. Compiles the plugin sources
# directly (non-ARA configuration) so it does not depend on the plugin wrapper targets.
juce_add_console_app(sessionbus_test PRODUCT_NAME "sessionbus_test")

set(ALIGNPRO_PLUGIN_SRC ${CMAKE_SOURCE_DIR}/plugin/Source)
file(GLOB ALIGNPRO_SBT_UI_SOURCES CONFIGURE_DEPENDS ${ALIGNPRO_PLUGIN_SRC}/ui/*.cpp)
target_sources(sessionbus_test PRIVATE
    main.cpp
    ${ALIGNPRO_PLUGIN_SRC}/PluginProcessor.cpp
    ${ALIGNPRO_PLUGIN_SRC}/PluginEditor.cpp
    ${ALIGNPRO_PLUGIN_SRC}/SessionBus.cpp
    ${ALIGNPRO_PLUGIN_SRC}/TrackProcessor.cpp
    ${ALIGNPRO_SBT_UI_SOURCES})
target_include_directories(sessionbus_test PRIVATE ${ALIGNPRO_PLUGIN_SRC} ${CMAKE_SOURCE_DIR}/tests)
target_compile_definitions(sessionbus_test PRIVATE
    JucePlugin_Name="AlignPro"
    JucePlugin_Enable_ARA=0
    # Real license enforcement: the stress test is never the force-licensed test build.
    ALIGNPRO_FORCE_LICENSED=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(sessionbus_test PRIVATE
    alignpro::dsp
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_cryptography   # juce::SHA256, used to verify signed license/activation proofs
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
set_target_properties(sessionbus_test PROPERTIES FOLDER "tools")
# Two independent processes, so ctest -j runs them side by side.
add_test(NAME sessionbus_test COMMAND sessionbus_test stress)
add_test(NAME session_features_test COMMAND sessionbus_test features)
set_tests_properties(sessionbus_test session_features_test PROPERTIES TIMEOUT 600)
