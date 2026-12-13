#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace samplex
{

class SampleXProcessor;

/** 4×4 pads with four banks (A–D), MPC-style layout: pad 1 bottom left, pad 16 top right.
    Bank A covers notes 36–51, B 52–67, C 68–83, D 84–99.

    - Click a pad: plays its note (velocity from the click height) and selects its cue.
    - Drag a waveform selection onto a pad: new cue on that note (Method C).
    - Drag a cue bar onto a pad: maps the cue to that note.
    - Drag a pad onto another pad: swaps them; with Alt (Option) held at the drop: copies.
    - Drop an audio file on a pad: loads it and maps the whole file to that pad.
    - Shift-click pads: multi-selection for batch edits (the cue controls' SELECTED scope).
    - Pads light up on incoming MIDI notes.
    - Computer keyboard: every pad has a key (default 1-4 / Q-R / A-F / Z-V, laid out like the
      pads, Z = pad 1). Right-click a pad to assign another key. Keys play the current bank. */
class PadGrid final : public juce::Component,
                      public juce::SettableTooltipClient,
                      public juce::DragAndDropTarget,
                      public juce::FileDragAndDropTarget
{
public:
    explicit PadGrid (SampleXProcessor&);

    void refresh();          // after a processor revision change
    void updateLights();     // called by a timer

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** Notes of the multi-selected pads (Shift-click), across banks. */
    [[nodiscard]] const std::vector<int>& getSelectedNotes() const noexcept { return selectedNotes; }
    void clearSelectedNotes() { selectedNotes.clear(); repaint(); }
    std::function<void()> onSelectionChanged;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    [[nodiscard]] static int noteForPad (int bank, int pad) noexcept { return 36 + bank * 16 + pad; }
    [[nodiscard]] int getBank() const noexcept { return bank; }
    void setBank (int newBank);
    std::function<void (int)> onBankChanged;

    // Computer keyboard ---------------------------------------------------------------
    /** Lower-case key per pad, 0 = none. */
    using KeyMap = std::array<juce::juce_wchar, 16>;
    [[nodiscard]] static KeyMap defaultKeys() noexcept;
    [[nodiscard]] static juce::String keysToString (const KeyMap&);
    [[nodiscard]] static KeyMap keysFromString (const juce::String&);
    [[nodiscard]] const KeyMap& getKeys() const noexcept { return keys; }
    void setKeys (const KeyMap&);
    std::function<void()> onKeysChanged;

    /** Call from the editor's keyPressed. Plays a pad, or finishes a key assignment. */
    bool handleKeyPress (const juce::KeyPress&);
    /** Call from keyStateChanged and a timer: releases pads whose key is up. */
    void releaseLiftedKeys();
    /** Starts assigning the next key pressed to this pad (Esc cancels). */
    void beginKeyAssignment (int pad);
    [[nodiscard]] int getKeyAssignmentPad() const noexcept { return assigningPad; }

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
    KeyMap keys = defaultKeys();
    std::array<int, 16> keyHeldNote {};   // note started by the key of each pad, -1 = none
    int assigningPad = -1;
    std::vector<int> selectedNotes;
    bool dragStarted = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadGrid)
};

} // namespace samplex
