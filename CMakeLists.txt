cmake_minimum_required(VERSION 3.22)

# Link the MSVC runtime statically so the Windows plugin loads on machines
# without the Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(AssemblageDAC31Platinum VERSION 1.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# DSP core: the emulated unit, no plugin-framework dependencies.
# ---------------------------------------------------------------------------
add_library(assemblage_dsp STATIC
  src/dsp/AssemblageDAC.cpp
  third_party/libhdcd/hdcd_decode2.c
  third_party/libhdcd/hdcd_analyze_tonegen.c
  third_party/libhdcd/hdcd_libversion.c
  third_party/libhdcd/hdcd_strings.c)
target_include_directories(assemblage_dsp PUBLIC src/dsp third_party/libhdcd)
if(MSVC)
  target_compile_options(assemblage_dsp PRIVATE /O2 /fp:precise)
else()
  target_compile_options(assemblage_dsp PRIVATE -O3 -fno-fast-math)
endif()

# Offline renderer used by the measurement suite.
add_executable(assemblage_render tools/render.cpp)
target_link_libraries(assemblage_render PRIVATE assemblage_dsp)

# ---------------------------------------------------------------------------
# Plugin (VST3 / AU / Standalone) via JUCE. Enable with
#   -DASSEMBLAGE_BUILD_PLUGIN=ON
# JUCE is fetched automatically, or point JUCE_DIR at a local checkout.
# ---------------------------------------------------------------------------
option(ASSEMBLAGE_BUILD_PLUGIN "Build the JUCE plugin" OFF)
if(ASSEMBLAGE_BUILD_PLUGIN)
  include(cmake/Plugin.cmake)
endif()

# Single-chip bench used by tools/calibrate.py
add_executable(pcm1704_bench tools/pcm1704_bench.cpp)
target_include_directories(pcm1704_bench PRIVATE src/dsp)

# Bench tools for the component models (see docs/COMPONENTS.md)
add_executable(unit_report tools/unit_report.cpp)
target_link_libraries(unit_report PRIVATE assemblage_dsp)
add_executable(jitter_bench tools/jitter_bench.cpp)
target_include_directories(jitter_bench PRIVATE src/dsp)
add_executable(psu_bench tools/psu_bench.cpp)
target_include_directories(psu_bench PRIVATE src/dsp)

# Opens the unit and runs audio through it; CI runs this on every platform.
add_executable(smoke_test tools/smoke_test.cpp)
target_link_libraries(smoke_test PRIVATE assemblage_dsp)

# Checks that nothing in the chain rounds the audio to 24 bits or fewer.
add_executable(precision_test tools/precision_test.cpp)
target_link_libraries(precision_test PRIVATE assemblage_dsp)

# Checks the PMD-200 filters and HDCD filter switching against published figures.
add_executable(pmd200_test tools/pmd200_test.cpp)
target_link_libraries(pmd200_test PRIVATE assemblage_dsp)

# Checks that the noise control removes the noise and nothing else.
add_executable(noise_test tools/noise_test.cpp)
target_link_libraries(noise_test PRIVATE assemblage_dsp)
