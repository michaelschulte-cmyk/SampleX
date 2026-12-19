#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "ContextBar.h"
#include "CuePanel.h"
#include "CueStrip.h"
#include "SourceDnaPanel.h"
#include "ExportPanel.h"
#include "FlipPanel.h"
#include "LookAndFeel.h"
#include "PadGrid.h"
#include "HeritagePanel.h"
#include "SmartCutPanel.h"
#include "Theme.h"
#include "WaveformView.h"

namespace samplex
{

class SampleXProcessor;

/** SampleX editor, laid out after Michael's compact design (2026-12-13): a low header with the
    wordmark, the sample display, the sample input (Source DNA) and A/B; a large dark waveform
    panel (about 54 % of the height) with transport, snap and zoom on top and the main actions
    below it; the 4x4 pads beside the compact cue controls; a status bar with the measured
    values and the FX panel. Everything else opens on demand, over the area it belongs to:
    Flip (right of the waveform), SmartCut / Heritage / Export / Source DNA (lower waveform),
    MORE cue settings and FX (bottom zone). Only working controls are shown.

    Everything is drawn at a fixed design size (baseWidth x baseHeight) and scaled as a whole,
    so the layout stays identical from 65 % to 200 % (HiDPI: JUCE renders at the display scale).
    Edition (Heritage/Midnight) and scale are app-wide preferences, not part of the project.

    Shortcuts (plug-in window focused; buttons are the fallback, hosts may keep keys):
    Space = play the selected cue while held, or play / stop the whole sample when no cue is
    selected. Enter = add cue from selection, Delete / Backspace = delete selected cue,
    L = lock/unlock, Left/Right = previous/next cue, Esc = close panels / deselect,
    Cmd/Ctrl+Z = undo, Shift+Cmd/Ctrl+Z or Cmd/Ctrl+Y = redo. */
class SampleXEditor final : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            public juce::FileDragAndDropTarget,
                            public juce::TextDragAndDropTarget,
                            private juce::Timer
{
public:
    static constexpr int baseWidth = 1280;
    static constexpr int baseHeight = 824;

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
    [[nodiscard]] FlipPanel& getFlipPanel() noexcept { return flipPanel; }
    [[nodiscard]] ExportPanel& getExportPanel() noexcept { return exportPanel; }
    void toggleExport();
    void toggleSourceDna();
    [[nodiscard]] SourceDnaPanel& getSourceDnaPanel() noexcept { return sourceDnaPanel; }
    void toggleFlip();
    void toggleFx();
    void toggleMore();
    [[nodiscard]] PadGrid& getPads() noexcept { return pads; }
    /** Updates every control from the processor (the timer does this on each revision). */
    void refreshControls();

private:
    void showStemProblem (const juce::String& text);
    int shownStemSerial = 0;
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
    void drawWordmark (juce::Graphics&, juce::Rectangle<float>);
    void drawStatusDisplay (juce::Graphics&, juce::Rectangle<int>);
    void closeWaveOverlays (juce::Component* keep);
    void resampleSelectedCue();
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, float level, float peakHold);
    void drawBox (juce::Graphics&, juce::Rectangle<int>, const juce::String& title, bool dark);
    void overlayChanged();
    [[nodiscard]] juce::String describeSource() const;

    SampleXProcessor& processor;
    SampleXLookAndFeel lookAndFeel;
    Content content { *this };
    juce::TooltipWindow tooltips { this, 600 };

    WaveformView waveform;
    CuePanel cuePanel;
    ContextBar contextBar;
    CueStrip cueStrip;
    SourceDnaPanel sourceDnaPanel;
    FlipPanel flipPanel;
    ExportPanel exportPanel;
    SmartCutPanel smartCutPanel;
    HeritagePanel heritagePanel;
    PadGrid pads;

    juce::TextButton playButton { "PLAY" }, loadButton { "Load" }, prevSourceButton { "<" }, nextSourceButton { ">" },
        relinkButton { "Relink..." }, addCueButton { "Add Cue" }, deleteButton { "Delete" }, lockButton { "Lock" },
        undoButton { "Undo" }, redoButton { "Redo" }, chopButton { "Live Chop" }, smartCutButton { "SmartCut" }, heritageToolButton { "Heritage" }, exportToolButton { "EXPORT" },
        heritageButton { "Heritage" }, midnightButton { "Midnight" }, flipButton { "FLIP" }, resampleButton { "RESAMPLE" }, stemsButton { "STEMS" },
        inputButton { "CLEAN" }, abButton { "A/B" }, fxButton { "FX" }, closeMoreButton { "CLOSE" };
    juce::ComboBox snapBox, holdBox;
    bool flipOpen = false, fxOpen = false, moreOpen = false;
    juce::String resampleStatus, mappingShown;
    juce::TextButton bankButtons[4], fullLevelButton { "FULL LEVEL" };
    juce::ComboBox sourceBox, keyModeBox, scaleBox, repeatBox, levelsBox;
    juce::ToggleButton layerButton { "Layer same note" };
    struct FxKnob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::String line1, line2;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
        juce::Rectangle<int> textArea;
    };
    FxKnob tapeKnob, crushKnob, filterKnob, spaceKnob, outputKnob;
    [[nodiscard]] std::array<FxKnob*, 5> fxKnobs() noexcept { return { &tapeKnob, &crushKnob, &filterKnob, &spaceKnob, &outputKnob }; }
    juce::Slider globalPitchKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                 globalFineKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::SliderParameterAttachment> pitchAttachment, fineAttachment;
    juce::Rectangle<int> globalArea;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> headerArea, wordmarkArea, displayArea, inputArea, tabsArea, wavePanel, toolbarArea, waveArea, infoRow, actionRow,
        flipArea, overlayArea, perfArea, bankArea, perfRowArea, padArea, paramArea, moreArea, moreDarkArea,
        fxArea, meterArea, footerArea, globalTextArea;
    juce::String lastInfo;
    std::uint64_t lastRevision = ~0ull;
    float meterL = 0.0f, meterR = 0.0f, holdL = 0.0f, holdR = 0.0f;
    int auditionNote = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXEditor)
};

} // namespace samplex
