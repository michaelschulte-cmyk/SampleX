#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "AssetLoader.h"
#include "samplex/core/Cue.h"
#include "samplex/core/PeakCache.h"
#include "samplex/core/PreviewSampler.h"
#include "samplex/core/RealtimeExchange.h"

namespace samplex
{

/** Phase 3: loads one source by drag & drop or file chooser, draws its real waveform and
    plays it on any MIDI note (stop-gap preview player until the Phase 5 voice engine). */
class SampleXProcessor final : public juce::AudioProcessor,
                               private juce::Timer
{
public:
    SampleXProcessor();
    ~SampleXProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int stateVersion = 2;

    // Message-thread API for the editor --------------------------------------
    void loadFile (const juce::File& file);
    [[nodiscard]] AssetLoader& getLoader() noexcept { return loader; }
    [[nodiscard]] core::AudioAssetPtr getCurrentAsset() const { return assets.getCurrent(); }
    [[nodiscard]] const core::PeakCache* getPeakCache() const noexcept { return peakCache.get(); }
    [[nodiscard]] const core::PreviewSampler& getPreview() const noexcept { return preview; }
    [[nodiscard]] juce::String getSourcePath() const { return sourcePath; }

    /** Picks up decoded assets, extends the peak cache and frees retired assets.
        Called by the internal timer; public so tests can drive it without a message loop. */
    void pollBackgroundWork();

    /** Incremented whenever the waveform data changes; lets the editor repaint only when needed. */
    [[nodiscard]] std::uint64_t getWaveformRevision() const noexcept { return waveformRevision; }

private:
    void timerCallback() override;

    AssetLoader loader;
    core::RealtimeExchange<core::AudioAsset> assets;
    std::unique_ptr<core::PeakCache> peakCache;   // message thread only
    core::PreviewSampler preview;                 // audio thread
    core::CueCollection cues;                     // message thread only for now
    juce::String sourcePath;                      // kept even if the file is missing
    std::uint64_t waveformRevision = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXProcessor)
};

} // namespace samplex
