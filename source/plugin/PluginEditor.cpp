#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, theme::panelGraphite);
        b.setColour (juce::TextButton::textColourOffId, theme::textOnDark);
        b.setWantsKeyboardFocus (false);
    }
}

SampleXEditor::SampleXEditor (SampleXProcessor& p)
    : AudioProcessorEditor (p), processor (p), waveform (p), cuePanel (p), pads (p)
{
    addAndMakeVisible (waveform);
    addAndMakeVisible (cuePanel);
    addAndMakeVisible (pads);

    for (auto* b : { &loadButton, &relinkButton, &addCueButton, &deleteButton, &lockButton, &undoButton, &redoButton, &chopButton })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }

    loadButton.onClick = [this] { openFileChooser (false); };
    relinkButton.onClick = [this] { openFileChooser (true); };
    addCueButton.onClick = [this] { addCueFromSelection(); };
    deleteButton.onClick = [this] { processor.deleteCue (processor.getSelectedCue()); };
    lockButton.onClick = [this] { processor.toggleCueLock (processor.getSelectedCue()); };
    undoButton.onClick = [this] { processor.undo(); };
    redoButton.onClick = [this] { processor.redo(); };

    chopButton.setColour (juce::TextButton::buttonOnColourId, theme::cueRust);
    chopButton.setTooltip ("Plays the file; every key or pad you press starts a new cue there. Press again to stop.");
    chopButton.onClick = [this]
    {
        if (processor.isLiveChopping())
            processor.stopLiveChop();
        else
            processor.startLiveChop();
    };

    keyModeBox.addItemList ({ "Keys: Slice", "Keys: Chromatic", "Keys: Hybrid" }, 1);
    keyModeBox.setTooltip ("Slice: each key plays its cue. Chromatic: all keys play the chromatic cue, transposed. "
                           "Hybrid: mapped keys play their cue, the others the chromatic cue.");
    keyModeBox.setColour (juce::ComboBox::backgroundColourId, theme::panelGraphite);
    keyModeBox.setColour (juce::ComboBox::textColourId, theme::textOnDark);
    keyModeBox.setColour (juce::ComboBox::arrowColourId, theme::textOnDark);
    keyModeBox.setWantsKeyboardFocus (false);
    keyModeBox.onChange = [this] { processor.setKeyMode (static_cast<core::KeyMode> (keyModeBox.getSelectedId() - 1)); };
    addAndMakeVisible (keyModeBox);

    layerButton.setTooltip ("Off: mapping a key that is already used moves it to the new cue. On: both cues play together.");
    layerButton.setColour (juce::ToggleButton::textColourId, theme::textGraphite);
    layerButton.setColour (juce::ToggleButton::tickColourId, theme::brandCopper);
    layerButton.setColour (juce::ToggleButton::tickDisabledColourId, theme::textGraphite.withAlpha (0.5f));
    layerButton.setWantsKeyboardFocus (false);
    layerButton.onClick = [this] { processor.setLayerOnCollision (layerButton.getToggleState()); };
    addAndMakeVisible (layerButton);

    sourceBox.setTextWhenNothingSelected ("No source");
    sourceBox.onChange = [this]
    {
        if (const auto id = sourceBox.getSelectedId(); id > 0)
            processor.setActiveSource (core::AssetId { static_cast<std::uint64_t> (id) });
    };
    addAndMakeVisible (sourceBox);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (900, 500, 3840, 2160);
    setSize (1280, 720);
    refreshControls();
    lastInfo = describeSource();
    addCueButton.setEnabled (false);
    startTimerHz (30);
}

void SampleXEditor::resized()
{
    auto area = getLocalBounds().reduced (24);
    headerArea = area.removeFromTop (56);

    auto headerRight = headerArea;
    loadButton.setBounds (headerRight.removeFromRight (90).withSizeKeepingCentre (90, 30));
    headerRight.removeFromRight (8);
    sourceBox.setBounds (headerRight.removeFromRight (280).withSizeKeepingCentre (280, 30));

    area.removeFromTop (8);
    auto toolbar = area.removeFromTop (32);

    for (auto* b : { &addCueButton, &deleteButton, &lockButton, &undoButton, &redoButton })
    {
        b->setBounds (toolbar.removeFromLeft (90).reduced (0, 1));
        toolbar.removeFromLeft (6);
    }

    chopButton.setBounds (toolbar.removeFromLeft (100).reduced (0, 1));
    toolbar.removeFromLeft (12);
    keyModeBox.setBounds (toolbar.removeFromLeft (150).reduced (0, 1));
    toolbar.removeFromLeft (8);
    layerButton.setBounds (toolbar.removeFromLeft (140));
    relinkButton.setBounds (toolbar.removeFromRight (100).reduced (0, 1));

    area.removeFromTop (8);
    infoArea = area.removeFromTop (20);
    area.removeFromTop (6);
    auto bottom = area.removeFromBottom (juce::jlimit (180, 280, area.getHeight() / 2 - 40));
    area.removeFromBottom (10);
    waveform.setBounds (area);

    pads.setBounds (bottom.removeFromRight (bottom.getHeight() - 30 + 0));
    bottom.removeFromRight (10);
    cuePanel.setBounds (bottom);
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

bool SampleXEditor::keyPressed (const juce::KeyPress& key)
{
    const auto cmd = key.getModifiers().isCommandDown();
    const auto shift = key.getModifiers().isShiftDown();
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (cmd && (key.getKeyCode() == 'Z' || ch == 'z'))
        return shift ? processor.redo() : processor.undo();

    if (cmd && (key.getKeyCode() == 'Y' || ch == 'y'))
        return processor.redo();

    if (! cmd && (ch == 'c' || key == juce::KeyPress::returnKey))
    {
        addCueFromSelection();
        return true;
    }

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        return processor.deleteCue (processor.getSelectedCue());

    if (! cmd && ch == 'l')
        return processor.toggleCueLock (processor.getSelectedCue());

    return false;
}

void SampleXEditor::addCueFromSelection()
{
    if (const auto sel = waveform.getSelection())
        if (processor.addCue (*sel))
            waveform.clearSelection();
}

void SampleXEditor::timerCallback()
{
    if (processor.getRevision() != lastRevision)
        refreshControls();

    const auto info = describeSource();

    if (info != lastInfo)
    {
        lastInfo = info;
        repaint (infoArea);
    }

    addCueButton.setEnabled (waveform.getSelection().has_value());
    pads.updateLights();
}

void SampleXEditor::refreshControls()
{
    lastRevision = processor.getRevision();
    cuePanel.refresh();
    pads.refresh();
    keyModeBox.setSelectedId (static_cast<int> (processor.getKeyMode()) + 1, juce::dontSendNotification);
    layerButton.setToggleState (processor.getLayerOnCollision(), juce::dontSendNotification);
    chopButton.setToggleState (processor.isLiveChopping(), juce::dontSendNotification);
    chopButton.setButtonText (processor.isLiveChopping() ? "Stop Chop (" + juce::String (processor.getNumChopMarks()) + ")" : "Live Chop");

    // Source selector.
    sourceBox.clear (juce::dontSendNotification);

    for (const auto& slot : processor.getSources().slots())
    {
        auto name = juce::File (slot->ref.path).getFileName();

        if (slot->status == SourceManager::Status::missing || slot->status == SourceManager::Status::failed)
            name << "  (missing)";

        sourceBox.addItem (name, static_cast<int> (slot->ref.id.value));
    }

    sourceBox.setSelectedId (static_cast<int> (processor.getActiveSourceId().value), juce::dontSendNotification);

    const auto* slot = processor.getActiveSlot();
    relinkButton.setVisible (slot != nullptr
                             && (slot->status == SourceManager::Status::missing || slot->status == SourceManager::Status::failed));

    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    deleteButton.setEnabled (cue != nullptr && ! cue->locked);
    lockButton.setEnabled (cue != nullptr);
    lockButton.setButtonText (cue != nullptr && cue->locked ? "Unlock" : "Lock");
    undoButton.setEnabled (processor.canUndo());
    redoButton.setEnabled (processor.canRedo());
}

juce::String SampleXEditor::describeSource() const
{
    const auto* slot = processor.getActiveSlot();

    if (slot == nullptr)
        return {};

    if (slot->asset == nullptr)
        return juce::File (slot->ref.path).getFileName();

    const auto& asset = *slot->asset;
    const double seconds = static_cast<double> (asset.lengthInFrames()) / asset.sampleRate();
    juce::String info = juce::File (asset.sourcePath()).getFileName()
                      + "   |   " + juce::String (asset.sampleRate() / 1000.0, 1) + " kHz"
                      + "   |   " + (asset.numChannels() == 1 ? "Mono" : "Stereo")
                      + "   |   " + juce::String (seconds, 2) + " s";

    if (const auto* cue = processor.getCues().find (processor.getSelectedCue()))
        info << "   |   Cue " << juce::String (cue->id.value) << ": " << juce::String (cue->range.start)
             << " - " << juce::String (cue->range.end) << " samples"
             << " (" << juce::String (static_cast<double> (cue->range.length()) / asset.sampleRate() * 1000.0, 1) << " ms)"
             << (cue->playback.midiNote >= 0 ? "   |   Note " + CuePanel::noteName (cue->playback.midiNote) : juce::String ("   |   No note"));
    else
        info << "   |   Drag to select, then Add Cue. New cues are mapped from C1 (36) upwards.";

    return info;
}

void SampleXEditor::openFileChooser (bool relink)
{
    chooser = std::make_unique<juce::FileChooser> (relink ? "Find the missing audio file" : "Load audio",
                                                   juce::File(), processor.getLoader().getSupportedWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, relink] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (! file.existsAsFile())
                                  return;

                              if (relink)
                                  processor.relinkActiveSource (file);
                              else
                                  processor.loadFile (file);
                          });
}

} // namespace samplex
