#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace samplex
{

class SampleXProcessor;

/** Phase 2 placeholder editor. Shows brand colours from docs/DESIGN_SYSTEM.md and an
    honest empty-state message. No decorative or fake waveform is drawn. */
class SampleXEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SampleXEditor (SampleXProcessor&);
    ~SampleXEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override {}

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXEditor)
};

} // namespace samplex
