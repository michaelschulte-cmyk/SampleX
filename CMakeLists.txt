cmake_minimum_required(VERSION 3.22)

project(SampleX VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

option(SAMPLEX_BUILD_PLUGIN "Build the JUCE plug-in targets" ON)
option(SAMPLEX_BUILD_TESTS "Build unit tests" ON)

include(cmake/Dependencies.cmake)

# Core: framework-independent model and DSP code. Must never depend on JUCE GUI.
add_subdirectory(source/core)

if(SAMPLEX_BUILD_PLUGIN)
    add_subdirectory(source/plugin)
endif()

if(SAMPLEX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
