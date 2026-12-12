#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

SampleXEditor::SampleXEditor (SampleXProcessor& p)
    : AudioProcessorEditor (p), processor (p), waveform (p)
{
    addAndMakeVisible (waveform);
    addAndMakeVisible (loadButton);
    loadButton.setColour (juce::TextButton::buttonColourId, theme::panelGraphite);
    loadButton.setColour (juce::TextButton::textColourOffId, theme::textOnDark);
    loadButton.onClick = [this] { openFileChooser(); };

    setResizable (true, true);
    setResizeLimits (800, 450, 3840, 2160);
    setSize (1280, 720);
    lastInfo = describeSource();
    startTimerHz (10);
}

void SampleXEditor::resized()
{
    auto area = getLocalBounds().reduced (24);
    headerArea = area.removeFromTop (64);
    loadButton.setBounds (headerArea.withLeft (headerArea.getRight() - 110).withSizeKeepingCentre (110, 32));
    area.removeFromTop (12);
    infoArea = area.removeFromTop (22);
    area.removeFromTop (8);
    waveform.setBounds (area.removeFromTop (juce::jmax (200, area.getHeight() * 2 / 3)));
}

void SampleXEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::chassisIvory);

    auto header = headerArea;
    g.setColour (theme::textGraphite);
    g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    g.drawText ("SAMPLE", header.removeFromLeft (170), juce::Justification::centredLeft);
    g.setColour (theme::brandCopper);
    g.drawText ("X", header.removeFromLeft (40), juce::Justification::centredLeft);
    g.setColour (theme::textGraphite);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText ("BY MZO BEATZ", header, juce::Justification::centredLeft);

    g.setFont (juce::FontOptions (14.0f));
    g.drawText (lastInfo, infoArea, juce::Justification::centredLeft);
}

void SampleXEditor::timerCallback()
{
    const auto info = describeSource();

    if (info != lastInfo)
    {
        lastInfo = info;
        repaint (infoArea);
    }
}

juce::String SampleXEditor::describeSource() const
{
    const auto asset = processor.getCurrentAsset();

    if (asset == nullptr)
        return processor.getSourcePath().isNotEmpty() ? juce::File (processor.getSourcePath()).getFileName() : juce::String();

    const double seconds = static_cast<double> (asset->lengthInFrames()) / asset->sampleRate();
    return juce::File (asset->sourcePath()).getFileName()
         + "   |   " + juce::String (asset->sampleRate() / 1000.0, 1) + " kHz"
         + "   |   " + (asset->numChannels() == 1 ? "Mono" : "Stereo")
         + "   |   " + juce::String (seconds, 2) + " s"
         + "   |   " + juce::String (asset->lengthInFrames()) + " samples"
         + "   |   Play any MIDI note";
}

void SampleXEditor::openFileChooser()
{
    chooser = std::make_unique<juce::FileChooser> ("Load audio", juce::File(), processor.getLoader().getSupportedWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (file.existsAsFile())
                                  processor.loadFile (file);
                          });
}

} // namespace samplex
