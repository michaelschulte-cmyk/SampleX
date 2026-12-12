#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "samplex/core/Cue.h"

namespace samplex
{

/** Phase 2 shell: accepts MIDI, outputs silence, saves a versioned state.
    Playback, assets and cues are added in Phases 3–5. */
class SampleXProcessor final : public juce::AudioProcessor
{
public:
    SampleXProcessor();
    ~SampleXProcessor() override = default;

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

    static constexpr int stateVersion = 1;

private:
    core::CueCollection cues; // message-thread only for now

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXProcessor)
};

} // namespace samplex
