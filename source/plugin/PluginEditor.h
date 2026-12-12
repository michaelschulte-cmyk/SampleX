#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "CuePanel.h"
#include "LookAndFeel.h"
#include "PadGrid.h"
#include "HeritagePanel.h"
#include "SmartCutPanel.h"
#include "Theme.h"
#include "WaveformView.h"

namespace samplex
{

class SampleXProcessor;

/** SampleX editor (Phase 7), laid out after design/reference_heritage_v1.jpeg:
    header with wordmark and status display, dark waveform panel with toolbar and the cue
    parameter strip, ivory performance zone with banks, pads and output.

    Everything is drawn at a fixed design size (baseWidth × baseHeight) and scaled as a whole,
    so the layout stays identical from 75 % to 200 %. Edition (Heritage/Midnight) and scale are
    app-wide preferences, not part of the project.

    Shortcuts (plug-in window focused; buttons are the fallback, hosts may keep keys):
    C / Enter = add cue from selection, Delete / Backspace = delete selected cue,
    L = lock/unlock, Left/Right = previous/next cue, Space = play the selected cue,
    Cmd/Ctrl+Z = undo, Shift+Cmd/Ctrl+Z or Cmd/Ctrl+Y = redo. */
class SampleXEditor final : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            public juce::FileDragAndDropTarget,
                            public juce::TextDragAndDropTarget,
                            private juce::Timer
{
public:
    static constexpr int baseWidth = 1280;
    static constexpr int baseHeight = 820;

    explicit SampleXEditor (SampleXProcessor&);
    ~SampleXEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    // Audio files dropped anywhere in the window (Finder, or a DAW that drags files/paths).
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool isInterestedInTextDrag (const juce::String&) override;
    void textDropped (const juce::String&, int x, int y) override;
    /** Audio files named by a drag: plain paths or file:// URLs, one per line. */
    [[nodiscard]] juce::Array<juce::File> audioFilesIn (const juce::StringArray&) const;

    void setEdition (theme::Edition);
    void setUiScale (float scale);
    /** Opens or closes the SmartCut panel (toolbar button). */
    void toggleSmartCut();
    [[nodiscard]] SmartCutPanel& getSmartCutPanel() noexcept { return smartCutPanel; }
    void toggleHeritage();
    [[nodiscard]] HeritagePanel& getHeritagePanel() noexcept { return heritagePanel; }

private:
    struct Content final : public juce::Component
    {
        explicit Content (SampleXEditor& e) : owner (e) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }
        SampleXEditor& owner;
    };

    void timerCallback() override;
    void paintContent (juce::Graphics&);
    void layoutContent();
    void openFileChooser (bool relink);
    void addCueFromSelection();
    void selectNeighbourCue (int direction);
    void refreshControls();
    void drawWordmark (juce::Graphics&, juce::Rectangle<float>);
    void drawStatusDisplay (juce::Graphics&, juce::Rectangle<int>);
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, float level, float peakHold);
    [[nodiscard]] juce::String describeSource() const;

    SampleXProcessor& processor;
    SampleXLookAndFeel lookAndFeel;
    Content content { *this };
    juce::TooltipWindow tooltips { this, 600 };

    WaveformView waveform;
    CuePanel cuePanel;
    SmartCutPanel smartCutPanel;
    HeritagePanel heritagePanel;
    PadGrid pads;

    juce::TextButton loadButton { "Load" }, prevSourceButton { "<" }, nextSourceButton { ">" },
        relinkButton { "Relink..." }, addCueButton { "Add Cue" }, deleteButton { "Delete" }, lockButton { "Lock" },
        undoButton { "Undo" }, redoButton { "Redo" }, chopButton { "Live Chop" }, smartCutButton { "SmartCut" }, heritageToolButton { "Heritage" },
        heritageButton { "Heritage" }, midnightButton { "Midnight" };
    juce::TextButton bankButtons[4];
    juce::ComboBox sourceBox, keyModeBox, scaleBox;
    juce::ToggleButton layerButton { "Layer same note" };
    juce::Slider outputKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider globalPitchKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                 globalFineKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::SliderParameterAttachment> pitchAttachment, fineAttachment;
    juce::Rectangle<int> globalArea;
    std::unique_ptr<juce::SliderParameterAttachment> outputAttachment;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> headerArea, statusArea, wavePanel, toolbarArea, infoArea, stripArea,
        perfArea, bankArea, padArea, outputArea, meterArea;
    juce::String lastInfo;
    std::uint64_t lastRevision = ~0ull;
    float meterL = 0.0f, meterR = 0.0f, holdL = 0.0f, holdR = 0.0f;
    int auditionNote = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXEditor)
};

} // namespace samplex
