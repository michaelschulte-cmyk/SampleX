add_library(samplex_core STATIC
    src/SourceRange.cpp
    src/Cue.cpp
    src/AudioAsset.cpp
    src/PeakCache.cpp
    src/VoiceEngine.cpp
    src/SmartCut.cpp
    src/Heritage.cpp
    src/Analysis.cpp
    src/Flip.cpp
    src/ExportPrep.cpp
    src/SourceDna.cpp
    src/StemSplit.cpp
    src/StemUNet.cpp)

add_library(samplex::core ALIAS samplex_core)

target_include_directories(samplex_core PUBLIC include)
target_compile_features(samplex_core PUBLIC cxx_std_20)
set_target_properties(samplex_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(samplex_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(samplex_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

find_package(Threads REQUIRED)
target_link_libraries(samplex_core PUBLIC Threads::Threads)

# Signalsmith Stretch (header-only, MIT) for elastic voices, used only inside VoiceEngine.cpp.
target_link_libraries(samplex_core PRIVATE signalsmith-stretch)
