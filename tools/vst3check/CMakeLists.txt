# vst3check: JUCE-based scanner/host smoke test for the built VST3 (needs JUCE, so only with the plugin build).
juce_add_console_app(vst3check PRODUCT_NAME "vst3check")
target_sources(vst3check PRIVATE main.cpp)
target_compile_definitions(vst3check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(vst3check PRIVATE juce::juce_audio_utils juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
set_target_properties(vst3check PROPERTIES FOLDER "tools")
