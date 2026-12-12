#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "samplex/core/PeakCache.h"

namespace samplex
{

class SampleXProcessor;

/** WaveX, Phase 3: draws the real loaded audio from the peak cache.

    - Mouse wheel: zoom around the mouse position; Shift + wheel or horizontal wheel: scroll.
    - Drag: scroll. Double-click: show the whole file.
    - Overview strip shows the complete file and the visible window.
    - At high zoom individual samples are drawn as points.
    - Accepts audio files by drag and drop. */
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
    void mouseDoubleClick (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void drawChannel (juce::Graphics&, juce::Rectangle<int> area, int channel, core::SourceRange range, juce::Colour);
    void drawOverview (juce::Graphics&, juce::Rectangle<int> area);
    void clampView();
    [[nodiscard]] core::SamplePosition xToPosition (float x) const;
    [[nodiscard]] float positionToX (double pos) const;

    SampleXProcessor& processor;
    juce::Rectangle<int> mainArea, overviewArea;

    core::SamplePosition viewStart = 0;
    core::SamplePosition viewLength = 0; // 0 = whole file
    core::SamplePosition dragStartView = 0;
    std::uint64_t lastRevision = ~0ull;
    std::uint64_t lastAssetId = 0;
    bool dragHover = false;
    std::vector<core::MinMax> scratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};

} // namespace samplex
