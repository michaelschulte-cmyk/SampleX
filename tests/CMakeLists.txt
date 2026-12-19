add_executable(samplex_core_tests
    core/SourceRangeTests.cpp
    core/CueTests.cpp
    core/AudioAssetTests.cpp
    core/PeakCacheTests.cpp
    core/RealtimeExchangeTests.cpp
    core/UndoHistoryTests.cpp
    core/SincInterpolatorTests.cpp
    core/VoiceEngineTests.cpp
    core/SpscQueueTests.cpp
    core/ElasticTests.cpp
    core/SmartCutTests.cpp
    core/HeritageTests.cpp
    core/AnalysisTests.cpp
    core/ExportTests.cpp
    core/SourceDnaTests.cpp
    core/StemSplitTests.cpp
    core/StemUNetTests.cpp)

target_link_libraries(samplex_core_tests PRIVATE samplex::core Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(samplex_core_tests)

# Integration tests against the real plug-in code (JUCE). Needs a display on Linux (xvfb-run).
if(SAMPLEX_BUILD_PLUGIN)
    # Links the plug-in's shared-code library. JUCE module sources are compiled only once,
    # inside SampleX; the test only needs the module headers.
    add_executable(samplex_plugin_tests plugin/PluginIntegrationTests.cpp)
    target_include_directories(samplex_plugin_tests PRIVATE ${juce_SOURCE_DIR}/modules)
    target_compile_definitions(samplex_plugin_tests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_MODULE_AVAILABLE_juce_audio_formats=1 JUCE_MODULE_AVAILABLE_juce_gui_basics=1)
    target_link_libraries(samplex_plugin_tests PRIVATE SampleX samplex::core Catch2::Catch2WithMain)
    catch_discover_tests(samplex_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()
