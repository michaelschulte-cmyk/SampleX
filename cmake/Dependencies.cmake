# All third-party dependencies are pinned to exact commits.
# Update only deliberately, and record the change in docs/LICENSING.md.

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Signalsmith Linear 0.6.4 (MIT): FFT and vector helpers used by Signalsmith Stretch.
FetchContent_Declare(signalsmith-linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG        de55e6a50ffcf6f8f43f649692d94691c7025151 # 0.6.4
    GIT_SHALLOW    FALSE)
FetchContent_MakeAvailable(signalsmith-linear)

# Signalsmith Stretch 1.4.0 (MIT): pitch/time stretching for Elastic (Phase 8).
FetchContent_Declare(signalsmith-stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        a670068d9aeb64913331d5cc29337b19a457a7df # 1.4.0
    GIT_SHALLOW    FALSE)
FetchContent_MakeAvailable(signalsmith-stretch)
# Third-party headers: no warnings from their code in our strict builds.
set_target_properties(signalsmith-stretch signalsmith-linear PROPERTIES SYSTEM TRUE)

if(SAMPLEX_BUILD_PLUGIN)
    # JUCE 9.0.7 (commercial EULA / Starter tier, see docs/LICENSING.md)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a # 9.0.7
        GIT_SHALLOW    FALSE)
    FetchContent_MakeAvailable(juce)

    # clap-juce-extensions (MIT). JUCE 9.0.7 has no native CLAP client.
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        6da5b6dc5b3c342c99409410c2251c3f95a0b761 # main, 2026-12-09
        GIT_SUBMODULES_RECURSE TRUE)
    FetchContent_GetProperties(clap_juce_extensions)
    if(NOT clap_juce_extensions_POPULATED)
        FetchContent_Populate(clap_juce_extensions)
        add_subdirectory(${clap_juce_extensions_SOURCE_DIR} ${clap_juce_extensions_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
endif()

if(SAMPLEX_BUILD_TESTS)
    # Catch2 v3.16.1 (BSL-1.0)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        5010924c4d8e912e64fd64a11819eecacf572c06 # v3.16.1
        GIT_SHALLOW    FALSE)
    FetchContent_MakeAvailable(Catch2)
endif()
