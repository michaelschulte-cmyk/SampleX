#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace samplex
{

/** The compact cue controls beside the pads (Simple by default): play mode (Hold, One Shot,
    Loop, Toggle), Pitch, Speed, Gain, Release, the sampling machine, Reverse and the time mode.
    It says what the cue does in plain numbers: region length, playback length, speed ratio and
    pitch, which are separate things. MORE opens every other cue setting. Knob drags are one
    undo step. */
class CueStrip final : public juce::Component
{
public:
    explicit CueStrip (SampleXProcessor&);

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onMore;
    /** Notes of multi-selected pads; with more than one cue on them, edits apply to all. */
    std::function<std::vector<int>()> getSelectedNotes;
    void setMoreOpen (bool);

    /** "A03": bank letter and pad number of a note (36 = A01), or the note name off the pads. */
    [[nodiscard]] static juce::String padName (int note);

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::String name;
        std::function<juce::String (double)> format;
        juce::Rectangle<int> textArea;
    };

    void setupKnob (Knob&, const juce::String& name, double min, double max, double step, double def);
    void apply (const std::function<void (core::CuePlayback&)>&);
    [[nodiscard]] std::vector<core::CueId> batchCues() const;
    [[nodiscard]] double sourceRate() const;

    SampleXProcessor& processor;
    core::CueId shownCue;
    bool updating = false;

    std::array<juce::TextButton, 4> modeButtons;
    Knob pitch, speed, gain, release;
    juce::ComboBox machineBox, timeBox;
    juce::TextButton reverseButton { "REVERSE" }, lockButton { "LOCK" }, deleteButton { "DELETE" }, moreButton { "MORE" };
    juce::Rectangle<int> titleArea, infoArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CueStrip)
};

} // namespace samplex
