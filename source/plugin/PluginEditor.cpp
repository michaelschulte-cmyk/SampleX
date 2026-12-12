#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace samplex
{

namespace colours
{
    // Provisional tokens measured from design/reference_heritage_v1.jpeg (finalised in Phase 7).
    const juce::Colour chassisIvory { 0xffdbd8ce };
    const juce::Colour displayLcd   { 0xff222a2d };
    const juce::Colour brandCopper  { 0xffb77f58 };
    const juce::Colour textGraphite { 0xff2e3336 };
    const juce::Colour textOnDark   { 0xffd6d0c4 };
}

SampleXEditor::SampleXEditor (SampleXProcessor& p)
    : AudioProcessorEditor (p)
{
    setResizable (true, true);
    setResizeLimits (800, 450, 3840, 2160);
    setSize (1280, 720);
}

void SampleXEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::chassisIvory);

    auto area = getLocalBounds().reduced (24);
    auto header = area.removeFromTop (64);

    g.setColour (colours::textGraphite);
    g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    g.drawText ("SAMPLE", header.removeFromLeft (170), juce::Justification::centredLeft);
    g.setColour (colours::brandCopper);
    g.drawText ("X", header.removeFromLeft (40), juce::Justification::centredLeft);

    g.setColour (colours::textGraphite);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText ("BY MZO BEATZ", header, juce::Justification::centredLeft);

    area.removeFromTop (16);
    auto display = area.removeFromTop (area.getHeight() / 2);
    g.setColour (colours::displayLcd);
    g.fillRoundedRectangle (display.toFloat(), 8.0f);

    g.setColour (colours::textOnDark);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("Drop audio here (available from Phase 3)", display, juce::Justification::centred);
}

} // namespace samplex
