add_executable(samplex_core_tests
    core/SourceRangeTests.cpp
    core/CueTests.cpp)

target_link_libraries(samplex_core_tests PRIVATE samplex::core Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(samplex_core_tests)
