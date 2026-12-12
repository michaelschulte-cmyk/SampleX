#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "ValueBox.h"

namespace samplex
{

/** "Contextual controls" of the selected cue, on the dark panel: pitch, fine, time mode,
    length (elastic) or beats (sync), and the ADSR envelope. Every drag is one undo step. */
class ContextBar final : public juce::Component
{
public:
    explicit ContextBar (SampleXProcessor&);

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void apply (const std::function<void (core::CuePlayback&)>&);
    void gesture (juce::Slider&);

    SampleXProcessor& processor;
    core::CueId shownCue;
    bool updating = false;

    ValueBox pitch, fine, length, beats;
    juce::ComboBox timeBox;
    juce::Slider attack, decay, sustain, release;
    std::vector<std::pair<juce::Component*, juce::String>> labels;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ContextBar)
};

} // namespace samplex
