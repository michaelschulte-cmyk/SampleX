#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "samplex/core/Cue.h"

namespace samplex
{

class SampleXProcessor;

/** Parameter strip for the selected cue (design zone 3: under the waveform, dark).
    Every control writes through SampleXProcessor::setCuePlayback; knob drags are grouped
    into one undo step. Laid out for a 1248 × 128 area at 100 % scale. */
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
        juce::String name;
        juce::Rectangle<int> labelArea;
    };

    void setupKnob (Knob&, const juce::String& name, double min, double max, double step, double def, const juce::String& suffix, bool big = false);
    void setupCombo (juce::ComboBox&, const juce::String& name);
    void apply (const std::function<void (core::CuePlayback&)>& change);
    [[nodiscard]] juce::String formatTime (core::SamplePosition) const;

    SampleXProcessor& processor;
    core::CueId shownCue;
    bool updating = false;

    juce::ComboBox modeBox, loopBox, chokeBox, noteBox, channelBox, timeBox;
    std::vector<std::pair<juce::ComboBox*, juce::String>> comboLabels;      // label above
    std::vector<std::pair<juce::Component*, juce::String>> inlineLabels;    // label to the left
    juce::Slider stretchBar { juce::Slider::LinearBar, juce::Slider::TextBoxLeft },
                 beatsBar { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::ToggleButton reverseButton { "Reverse" }, monoButton { "Mono" }, chromaticButton { "Chromatic" };
    juce::TextButton learnButton { "Learn" };
    Knob pitch, fine, gain, pan, attack, release, xfade, velocity;
    juce::Rectangle<int> infoArea, pitchValueArea, fineValueArea;
    std::vector<int> separators;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CuePanel)
};

} // namespace samplex
