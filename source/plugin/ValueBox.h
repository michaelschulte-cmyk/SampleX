#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"

namespace samplex
{

/** A number in a dark display box (as in the design reference): drag up/down or use the
    wheel to change it, double-click to reset, small chevrons on the right. */
class ValueBox final : public juce::Slider
{
public:
    ValueBox() : juce::Slider (juce::Slider::RotaryVerticalDrag, juce::Slider::NoTextBox)
    {
        setMouseDragSensitivity (180);
        setWantsKeyboardFocus (false);
        setVelocityBasedMode (false);
        setSliderSnapsToMousePosition (false);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (theme::displayLcd);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (theme::panelLine);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        const float alpha = isEnabled() ? 1.0f : 0.4f;
        auto text = r.reduced (8.0f, 0.0f);
        auto chevrons = text.removeFromRight (10.0f);
        g.setColour (theme::ledAmber.withAlpha (alpha));
        g.setFont (theme::value (juce::jmin (17.0f, r.getHeight() * 0.62f)));
        g.drawText (getTextFromValue (getValue()), text, juce::Justification::centred);

        g.setColour (theme::textOnDarkMuted.withAlpha (alpha));
        const float cx = chevrons.getCentreX(), cy = chevrons.getCentreY();
        juce::Path p;
        p.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy - 6.5f);
        p.addTriangle (cx - 3.5f, cy + 2.0f, cx + 3.5f, cy + 2.0f, cx, cy + 6.5f);
        g.fillPath (p);
    }
};

} // namespace samplex
