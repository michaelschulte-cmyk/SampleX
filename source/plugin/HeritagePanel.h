#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace samplex
{

/** Heritage controls for the selected cue (Phase 10). Shown in place of the cue parameter
    strip. Machine buttons load a model's DNA; the knobs and boxes edit the DNA directly
    (the model is then shown as modified). Record-stage changes re-render the cue's print in
    the background; until it is ready the cue plays dry, and the panel says so. */
class HeritagePanel final : public juce::Component
{
public:
    explicit HeritagePanel (SampleXProcessor&);

    void open();
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return opened; }
    std::function<void()> onClosed;

    /** Re-reads the selected cue. Call on processor revision changes and from a timer. */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

    /** For tests: what the machine buttons do. */
    void chooseModel (core::HeritageModel);

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::String name;
    };

    void setupKnob (Knob&, const juce::String& name, double min, double max, double step, double def);
    void apply (const std::function<void (core::HeritageDna&)>& change);
    void setEnabledControls (bool);

    SampleXProcessor& processor;
    bool opened = false, updating = false;
    core::CueId shownCue;
    std::array<juce::TextButton, 6> modelButtons;
    Knob rate, bits, drive, recPitch, filter, reso;
    juce::TextButton rpmButton { "33 > 45" }, closeButton { "Close" };
    juce::ComboBox curveBox, inputBox, dacBox;
    juce::Rectangle<int> infoArea, knobLabels, comboLabelArea;
    std::vector<int> separators;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeritagePanel)
};

} // namespace samplex
