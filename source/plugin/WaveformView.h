#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "samplex/core/Cue.h"
#include "samplex/core/PeakCache.h"
#include "samplex/core/Analysis.h"

#include <optional>

namespace samplex
{

class SampleXProcessor;

/** WaveX: draws the real audio of the active source from its peak cache, plus its cues.

    Interaction:
    - Drag in the waveform: select a range (becomes a cue with "Add Cue" / C / Enter).
    - Click a cue bar in the lanes above the waveform: select the cue. Holding the mouse on a
      cue bar and pressing a MIDI key maps that key to the cue (Method A).
    - Drag a cue bar sideways: moves the cue. Drag its ends (in the lanes, or the selected cue's
      start/end lines in the waveform): changes start or end. One undo step per drag.
    - Drag a cue bar downwards (or Alt-drag), or drag from inside the selection, onto a pad (Method C).
    - Mouse wheel: zoom around the mouse. Shift + wheel / horizontal wheel / Shift + drag: scroll.
    - Overview strip: click or drag to jump. Double-click: whole file.
    - Accepts audio files by drag and drop (adds a new source, existing cues stay). */
class WaveformView final : public juce::Component,
                           public juce::FileDragAndDropTarget,
                           private juce::Timer
{
public:
    explicit WaveformView (SampleXProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    /** Current selection in source frames, if any. */
    [[nodiscard]] std::optional<core::SourceRange> getSelection() const noexcept { return selection; }
    void clearSelection() { selection.reset(); repaint(); }

    // Zoom (also on the buttons at the top right of the waveform) ---------------------
    void zoomBy (double factor);            // > 1 zooms in, around the view centre
    void zoomToFit();
    void zoomToSelection();                 // the selection, else the selected cue
    [[nodiscard]] core::SourceRange getViewRange() const noexcept { return { viewStart, viewStart + viewLength }; }
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

    // Snap and markers --------------------------------------------------------------------
    /** Where selections and cue edges snap. Cmd/Ctrl while dragging bypasses it. */
    enum class Snap { off, transient, beat, zero };
    void setSnapMode (Snap s) { snap = s; repaint(); }
    [[nodiscard]] Snap getSnapMode() const noexcept { return snap; }
    /** The analysis of the active source: its hits become transient markers and snap points,
        its tempo a beat and bar grid (only when a tempo was found). Cheap to call repeatedly. */
    void setAnalysis (const std::optional<core::SampleAnalysis>&);
    /** The snapped position for pos (in source frames), within maxPixels on screen. */
    [[nodiscard]] core::SamplePosition snapPosition (core::SamplePosition pos, float maxPixels = 10.0f) const;

    /** Length of a cue made by Hold. Press. Play. without dragging a range. */
    enum class HoldLength { nextHit, beat, bar, halfSecond };
    void setHoldLength (HoldLength l) { holdLength = l; }
    /** The range a hold at pos would map (exposed for tests). */
    [[nodiscard]] core::SourceRange holdRange (core::SamplePosition pos) const;
    /** Called by the editor after a hold-and-press made a cue: ends the gesture. */
    void holdCreated();

    /** SmartCut preview: dashed cut lines and the analysed range. Empty clears it. */
    void setCutPreview (std::vector<core::SamplePosition> cuts, std::optional<core::SourceRange> range);

    /** Lane assignment for overlapping cues: greedy, in start order. Exposed for tests. */
    static std::vector<int> assignLanes (const std::vector<const core::Cue*>& cuesSortedByStart);

private:
    enum class DragMode { none, select, scroll, overview, cueBar, moveSelection, cueStart, cueEnd, cueMove };

    /** Cue edge under the mouse: in the lanes any cue bar end, in the waveform the selected cue. */
    struct EdgeHit { core::CueId id; bool start = true; };
    [[nodiscard]] std::optional<EdgeHit> edgeAt (juce::Point<float>) const;
    void beginCueEdit (core::CueId, DragMode, core::SamplePosition anchor);

    void startDragToPad (const juce::String& description, const juce::String& label);

    void timerCallback() override;
    void layoutLanes();
    void drawChannel (juce::Graphics&, juce::Rectangle<int> area, int channel, core::SourceRange range, juce::Colour);
    void drawOverview (juce::Graphics&, juce::Rectangle<int> area);
    void drawCues (juce::Graphics&);
    void clampView();
    [[nodiscard]] core::SamplePosition xToPosition (float x) const;
    [[nodiscard]] float positionToX (double pos) const;
    [[nodiscard]] core::SamplePosition sourceLength() const;

    void zoomAround (core::SamplePosition anchor, double factor);
    void updateZoomButtons();

    SampleXProcessor& processor;
public:
    /** The zoom buttons (+, -, Sel, Fit). The editor may move them into its toolbar. */
    [[nodiscard]] std::array<juce::Button*, 4> getZoomButtons() noexcept { return { &zoomInButton, &zoomOutButton, &zoomSelButton, &zoomFitButton }; }

private:
    Snap snap = Snap::transient;
    HoldLength holdLength = HoldLength::nextHit;
    bool createByHold = false;
    bool snapBypass = false;
    std::vector<core::SamplePosition> transients;
    double beatFrames = 0.0;
    core::SamplePosition firstBeat = 0;
    std::size_t analysisSignature = 0;
    void drawGrid (juce::Graphics&);

    juce::TextButton zoomOutButton { "-" }, zoomInButton { "+" }, zoomFitButton { "Fit" }, zoomSelButton { "Sel" };
    juce::Rectangle<int> laneArea, mainArea, overviewArea;

    core::SamplePosition viewStart = 0;
    core::SamplePosition viewLength = 0; // 0 = whole file
    core::SamplePosition dragStartView = 0;
    core::SamplePosition dragAnchor = 0;
    DragMode dragMode = DragMode::none;
    std::optional<core::SourceRange> selection;
    core::CueId pressedCue;
    core::CueId editCue;
    core::SourceRange editOriginal;
    bool learnByHold = false;

    std::uint64_t lastRevision = ~0ull;
    std::uint64_t lastSource = 0;
    bool dragHover = false;
    std::vector<core::MinMax> scratch;
    std::vector<juce::Colour> columnColour;
    std::vector<core::SamplePosition> cutPreview;
    std::optional<core::SourceRange> cutPreviewRange; // waveform colour per pixel column (cue colours)

    struct CueBar { core::CueId id; juce::Rectangle<float> bounds; };
    std::vector<CueBar> cueBars; // hit-testing, rebuilt on paint

    static constexpr int laneHeight = 13;
    static constexpr int maxLanes = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};

} // namespace samplex
