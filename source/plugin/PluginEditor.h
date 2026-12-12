#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "CuePanel.h"
#include "PadGrid.h"
#include "WaveformView.h"

namespace samplex
{

class SampleXProcessor;

/** Phase 6 editor: header, source selector, cue actions, the WaveX waveform, the cue playback panel and the pads.
    Full layout per docs/DESIGN_SYSTEM.md follows in Phase 7.

    Shortcuts (when the plug-in window has keyboard focus; buttons are the fallback,
    since some hosts keep these keys for themselves):
    C / Enter = add cue from selection, Delete / Backspace = delete selected cue,
    L = lock/unlock, Cmd/Ctrl+Z = undo, Shift+Cmd/Ctrl+Z or Cmd/Ctrl+Y = redo. */
class SampleXEditor final : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            private juce::Timer
{
public:
    explicit SampleXEditor (SampleXProcessor&);
    ~SampleXEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void openFileChooser (bool relink);
    void addCueFromSelection();
    void refreshControls();
    [[nodiscard]] juce::String describeSource() const;

    SampleXProcessor& processor;
    WaveformView waveform;
    CuePanel cuePanel;
    PadGrid pads;
    juce::TextButton chopButton { "Live Chop" };
    juce::ComboBox keyModeBox;
    juce::ToggleButton layerButton { "Layer same note" };
    juce::TextButton loadButton { "Load" }, relinkButton { "Relink..." }, addCueButton { "Add Cue" },
        deleteButton { "Delete" }, lockButton { "Lock" }, undoButton { "Undo" }, redoButton { "Redo" };
    juce::ComboBox sourceBox;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> headerArea, infoArea;
    juce::String lastInfo;
    std::uint64_t lastRevision = ~0ull;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXEditor)
};

} // namespace samplex
