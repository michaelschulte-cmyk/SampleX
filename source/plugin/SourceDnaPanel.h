#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace samplex
{

/** Source DNA (virtual recording medium) and the sampling machine, as one overlay:
    Clean / Vinyl / Reel / Cassette, then Character, Noise and Input Drive. Advanced (on demand):
    wow and flutter, wear, tape speed, level match. The sampling machine sets the Heritage model
    of every unlocked cue of the active source (one undo step). Changes re-render the medium in
    the background; slider drags render once, when the drag ends. */
class SourceDnaPanel final : public juce::Component
{
public:
    explicit SourceDnaPanel (SampleXProcessor&);

    void open();
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return opened; }
    std::function<void()> onClosed;

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

    /** For tests and the header menu: what the medium buttons do. */
    void chooseMedium (core::MediaType);

private:
    struct MediumButton final : public juce::Button
    {
        MediumButton (core::MediaType t, const juce::String& name) : juce::Button (name), type (t) {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        core::MediaType type;
    };

    struct Row
    {
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::String name;
        std::function<juce::String (double)> format;
        juce::Rectangle<int> labelArea;
    };

    void setupRow (Row&, const juce::String& name, double min, double max, double step, double def,
                   std::function<juce::String (double)> format, std::function<void (core::MediaDna&, double)> write);
    void apply (const std::function<void (core::MediaDna&)>& change);

    SampleXProcessor& processor;
    bool opened = false, updating = false, showChain = false;
    std::array<std::unique_ptr<MediumButton>, 4> media;
    Row character, noise, drive, wow, wear;
    juce::ComboBox speedBox, machineBox;
    juce::ToggleButton matchButton { "Level match" }, advancedButton { "Advanced" }, chainButton { "Signal chain" };
    juce::TextButton applyMachineButton { "Apply to cues" }, closeButton { "Close" };
    juce::Rectangle<int> titleArea, machineLabel, chainArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceDnaPanel)
};

} // namespace samplex
