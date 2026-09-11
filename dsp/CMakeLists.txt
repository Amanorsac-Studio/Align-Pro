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
    # -ffast-math implies -ffinite-math-only on GCC/Clang, which lets the compiler treat
    # std::isfinite()/std::isnan() as compile-time constants (it assumes NaN/Inf can't occur) -
    # silently deleting the "a NaN input must not poison this state forever" guard in
    # CorrelationMeter::process(). MSVC's /fp:fast does not have this specific unsoundness, so
    # the bug was invisible on Windows and only surfaced building on macOS: after a NaN block,
    # value() got stuck returning 0.0 forever instead of recovering (found via CI, see git log).
    # This one file's NaN handling must stay IEEE-754-correct regardless of platform; the rest
    # of the DSP core keeps fast-math for speed.
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/Correlation.cpp PROPERTIES
        COMPILE_OPTIONS "-fno-fast-math")
endif()
set_target_properties(alignpro_dsp PROPERTIES FOLDER "dsp" POSITION_INDEPENDENT_CODE ON)
