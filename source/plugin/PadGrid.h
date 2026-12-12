#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace samplex
{

class SampleXProcessor;

/** 4×4 pads with four banks (A–D), MPC-style layout: pad 1 bottom left, pad 16 top right.
    Bank A covers notes 36–51, B 52–67, C 68–83, D 84–99.

    - Click a pad: plays its note (velocity from the click height) and selects its cue.
    - Drag a waveform selection onto a pad: new cue on that note (Method C).
    - Drag a cue bar onto a pad: maps the cue to that note.
    - Pads light up on incoming MIDI notes. */
class PadGrid final : public juce::Component,
                      public juce::DragAndDropTarget
{
public:
    explicit PadGrid (SampleXProcessor&);

    void refresh();          // after a processor revision change
    void updateLights();     // called by a timer

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    [[nodiscard]] static int noteForPad (int bank, int pad) noexcept { return 36 + bank * 16 + pad; }
    [[nodiscard]] int getBank() const noexcept { return bank; }
    void setBank (int newBank);
    std::function<void (int)> onBankChanged;

private:
    [[nodiscard]] int padAt (juce::Point<int>) const;
    [[nodiscard]] juce::Rectangle<int> padBounds (int pad) const;

    SampleXProcessor& processor;
    juce::Rectangle<int> gridArea;
    int bank = 0;
    int pressedPad = -1;
    int pressedNote = -1;
    int dropPad = -1;
    std::array<float, 16> glow {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadGrid)
};

} // namespace samplex
