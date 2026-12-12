#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace samplex
{

/** Draws all standard controls in the SampleX design language (docs/DESIGN_SYSTEM.md):
    dark knobs with a copper value arc, raised ivory or graphite keys, square amber LEDs,
    condensed uppercase labels and monospaced values. Colours come from theme tokens, so
    switching edition only needs a repaint. Vector only: sharp at every scale. */
class SampleXLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SampleXLookAndFeel();

    /** Re-reads the theme tokens into the standard colour ids. */
    void refreshColours();

    /** Mark a button as sitting on a dark panel (graphite key) instead of the ivory chassis. */
    static void setDarkKey (juce::Button&, bool dark = true);

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;

    void drawTooltip (juce::Graphics&, const juce::String& text, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
};

} // namespace samplex
