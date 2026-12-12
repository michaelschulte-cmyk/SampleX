#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "WaveformView.h"

namespace samplex
{

class SampleXProcessor;

/** Phase 3 editor: header, Load button, file info and the WaveX waveform.
    Full layout per docs/DESIGN_SYSTEM.md follows in Phase 7. */
class SampleXEditor final : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit SampleXEditor (SampleXProcessor&);
    ~SampleXEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void openFileChooser();
    [[nodiscard]] juce::String describeSource() const;

    SampleXProcessor& processor;
    WaveformView waveform;
    juce::TextButton loadButton { "Load" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> headerArea, infoArea;
    juce::String lastInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXEditor)
};

} // namespace samplex
