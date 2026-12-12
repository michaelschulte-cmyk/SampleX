#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace samplex
{

/** "Vintage sampler character" row: one segmented switch per Heritage model for the
    selected cue (two-line labels like the design reference) and a DNA button that opens the
    detailed Heritage controls. Names are ours; the tooltips say which machine inspired each. */
class VintageBar final : public juce::Component
{
public:
    explicit VintageBar (SampleXProcessor&);

    void refresh();
    std::function<void()> onOpenDna;
    void setDnaOpen (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Segment final : public juce::Button
    {
        Segment (const juce::String& top, const juce::String& bottom) : juce::Button (top), line1 (top), line2 (bottom) {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        juce::String line1, line2;
        bool first = false, last = false;
    };

    void choose (core::HeritageModel);

    SampleXProcessor& processor;
    std::vector<std::unique_ptr<Segment>> segments;
    juce::TextButton dnaButton { "DNA..." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VintageBar)
};

} // namespace samplex
