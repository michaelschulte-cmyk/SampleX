#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "samplex/core/Cue.h"

namespace samplex
{

class SampleXProcessor;

/** Compact editor for the selected cue's playback settings (Phase 5).
    Every control writes through SampleXProcessor::setCuePlayback; knob drags are grouped
    into one undo step. The full pad/inspector layout follows in Phase 7. */
class CuePanel final : public juce::Component
{
public:
    explicit CuePanel (SampleXProcessor&);

    /** Re-reads the selected cue. Call when the processor revision changes. */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

    [[nodiscard]] static juce::String noteName (int note);

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
    };

    void setupKnob (Knob&, const juce::String& name, double min, double max, double step, double def, const juce::String& suffix);
    void setupCombo (juce::ComboBox&, juce::Label&, const juce::String& name);
    void apply (const std::function<void (core::CuePlayback&)>& change);

    SampleXProcessor& processor;
    core::CueId shownCue;
    bool updating = false;

    juce::ComboBox modeBox, loopBox, chokeBox, noteBox, channelBox;
    juce::Label modeLabel, loopLabel, chokeLabel, noteLabel, channelLabel;
    juce::ToggleButton reverseButton { "Reverse" }, monoButton { "Mono" }, chromaticButton { "Chromatic" };
    juce::TextButton learnButton { "Learn" };
    Knob pitch, fine, gain, pan, attack, release, xfade, velocity;
    juce::Label emptyHint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CuePanel)
};

} // namespace samplex
