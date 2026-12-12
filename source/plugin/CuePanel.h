#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "samplex/core/Cue.h"

namespace samplex
{

class SampleXProcessor;

/** "Pad parameters" of the selected cue, on the ivory chassis beside the pads: volume, pan,
    start/end, velocity, loop crossfade, play mode, loop direction, note (with Learn), MIDI
    channel, choke group and the reverse / mono / chromatic switches. Pitch, time and the
    envelope live in the contextual controls above (ContextBar). Knob drags are one undo step. */
class CuePanel final : public juce::Component
{
public:
    explicit CuePanel (SampleXProcessor&);

    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

    [[nodiscard]] static juce::String noteName (int note);

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::String name;
        std::function<juce::String (double)> format;
        juce::Rectangle<int> textArea;
    };

    void setupKnob (Knob&, const juce::String& name, double min, double max, double step, double def);
    void apply (const std::function<void (core::CuePlayback&)>& change);
    [[nodiscard]] juce::String formatTime (core::SamplePosition) const;

    SampleXProcessor& processor;
    core::CueId shownCue;
    bool updating = false;

    juce::ComboBox modeBox, loopBox, chokeBox, noteBox, channelBox;
    juce::ToggleButton reverseButton { "Reverse" }, monoButton { "Mono" }, chromaticButton { "Chromatic" };
    juce::TextButton learnButton { "Learn" };
    Knob gain, pan, velocity, xfade;
    juce::Rectangle<int> headerArea, startArea, endArea;
    std::vector<std::pair<juce::Component*, juce::String>> labels;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CuePanel)
};

} // namespace samplex
