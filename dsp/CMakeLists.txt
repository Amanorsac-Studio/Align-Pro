# alignpro_dsp: pure C++17 DSP core. NO JUCE, no allocation in RT paths.
file(GLOB_RECURSE ALIGNPRO_DSP_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
file(GLOB_RECURSE ALIGNPRO_DSP_HEADERS CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/include/alignpro/*.h)

add_library(alignpro_dsp STATIC ${ALIGNPRO_DSP_SOURCES} ${ALIGNPRO_DSP_HEADERS})
add_library(alignpro::dsp ALIAS alignpro_dsp)
target_include_directories(alignpro_dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(alignpro_dsp PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(alignpro_dsp PRIVATE /W4 /fp:fast)
else()
    target_compile_options(alignpro_dsp PRIVATE -Wall -Wextra -ffast-math)
endif()
set_target_properties(alignpro_dsp PROPERTIES FOLDER "dsp" POSITION_INDEPENDENT_CODE ON)
