add_executable(benchengine main.cpp)
target_link_libraries(benchengine PRIVATE alignpro::dsp)
target_include_directories(benchengine PRIVATE ${CMAKE_SOURCE_DIR}/tests)
set_target_properties(benchengine PROPERTIES FOLDER "tools")
