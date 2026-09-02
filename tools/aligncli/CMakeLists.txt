# aligncli: console harness. WAV files in -> JSON analysis and aligned WAVs out. No JUCE.
file(GLOB ALIGNCLI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
if(ALIGNCLI_SOURCES)
    add_executable(aligncli ${ALIGNCLI_SOURCES})
    target_link_libraries(aligncli PRIVATE alignpro::dsp)
    set_target_properties(aligncli PROPERTIES FOLDER "tools")
endif()
