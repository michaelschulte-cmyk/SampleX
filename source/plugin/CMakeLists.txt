set(SAMPLEX_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND SAMPLEX_FORMATS AU)
endif()
# AAX is added in Phase 14 once the Avid developer agreement and PACE signing are in place.

juce_add_plugin(SampleX
    PRODUCT_NAME "SampleX"
    COMPANY_NAME "MZO Beatz"
    COMPANY_WEBSITE ""
    BUNDLE_ID "com.mzobeatz.samplex"
    PLUGIN_MANUFACTURER_CODE Mzob
    PLUGIN_CODE Smpx
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    FORMATS ${SAMPLEX_FORMATS})

target_sources(SampleX PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    AssetLoader.cpp
    SourceManager.cpp
    StateSerializer.cpp
    WaveformView.cpp
    CuePanel.cpp
    CueStrip.cpp
    SmartCutPanel.cpp
    SourceDnaPanel.cpp
    FlipPanel.cpp
    OutputRecorder.cpp
    ExportPanel.cpp
    HeritagePrinter.cpp
    MediaPrinter.cpp
    StemEngine.cpp
    HeritagePanel.cpp
    MasterFx.cpp
    ContextBar.cpp
    PadGrid.cpp
    Theme.cpp
    LookAndFeel.cpp)

# ONNX Runtime C API header only (MIT); the runtime itself is loaded at run time (StemEngine).
target_include_directories(SampleX PRIVATE ${CMAKE_SOURCE_DIR}/third_party/onnxruntime/include)

target_compile_definitions(SampleX PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

juce_add_binary_data(SampleXBinaryData
    NAMESPACE BinaryData
    SOURCES
        ${CMAKE_SOURCE_DIR}/resources/fonts/BarlowSemiCondensed-Medium.ttf
        ${CMAKE_SOURCE_DIR}/resources/fonts/BarlowSemiCondensed-SemiBold.ttf
        ${CMAKE_SOURCE_DIR}/resources/fonts/BarlowSemiCondensed-Bold.ttf
        ${CMAKE_SOURCE_DIR}/resources/fonts/IBMPlexMono-Medium.ttf)
set_target_properties(SampleXBinaryData PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_link_libraries(SampleX
    PRIVATE
        SampleXBinaryData
        samplex::core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_data_structures
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

clap_juce_extensions_plugin(TARGET SampleX
    CLAP_ID "com.mzobeatz.samplex"
    CLAP_FEATURES instrument sampler stereo)
