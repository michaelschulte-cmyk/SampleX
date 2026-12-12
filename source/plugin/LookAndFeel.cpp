#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    bool isDarkKey (const juce::Component& c) { return static_cast<bool> (c.getProperties()["darkKey"]); }
}

SampleXLookAndFeel::SampleXLookAndFeel()
{
    refreshColours();
}

void SampleXLookAndFeel::setDarkKey (juce::Button& b, bool dark)
{
    b.getProperties().set ("darkKey", dark);
}

void SampleXLookAndFeel::refreshColours()
{
    using namespace theme;
    setColour (juce::ResizableWindow::backgroundColourId, chassisIvory);
    setColour (juce::Label::textColourId, textGraphite);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineWhenEditingColourId, brandCopper);
    setColour (juce::Slider::textBoxTextColourId, textOnDark);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::rotarySliderFillColourId, brandCopper);
    setColour (juce::ComboBox::backgroundColourId, displayLcd);
    setColour (juce::ComboBox::textColourId, textOnDark);
    setColour (juce::ComboBox::outlineColourId, panelLine);
    setColour (juce::ComboBox::arrowColourId, textOnDarkMuted);
    setColour (juce::PopupMenu::backgroundColourId, panelWell);
    setColour (juce::PopupMenu::textColourId, textOnDark);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, brandCopper);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::ToggleButton::textColourId, textOnDark);
    setColour (juce::TooltipWindow::backgroundColourId, displayLcd);
    setColour (juce::TooltipWindow::textColourId, textOnDark);
    setColour (juce::TextEditor::backgroundColourId, displayLcd);
    setColour (juce::TextEditor::textColourId, textOnDark);
    setColour (juce::CaretComponent::caretColourId, ledAmber);
}

//==============================================================================
void SampleXLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const bool enabled = s.isEnabled();
    const auto copper = theme::brandCopper.withAlpha (enabled ? 1.0f : 0.35f);

    // Scale ticks.
    g.setColour (theme::textOnDarkMuted.withAlpha (enabled ? 0.55f : 0.25f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * static_cast<float> (i) / 10.0f;
        const auto p1 = centre.getPointOnCircumference (radius - 1.0f, a);
        const auto p2 = centre.getPointOnCircumference (radius - 3.5f, a);
        g.drawLine ({ p1, p2 }, 1.0f);
    }

    // Value arc (from centre for bipolar ranges).
    const float arcRadius = radius - 6.0f;
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float zeroAngle = bipolar ? start + static_cast<float> (s.valueToProportionOfLength (0.0)) * (end - start) : start;

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, start, end, true);
    g.setColour (theme::panelLine.withAlpha (0.9f));
    g.strokePath (track, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (std::abs (angle - zeroAngle) > 0.001f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle), true);
        g.setColour (copper);
        g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Knob body: dark, soft top light, thin rim.
    const float bodyR = arcRadius - 5.0f;
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (body.translated (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a5054), centre.x, body.getY(),
                                             juce::Colour (0xff1c2023), centre.x, body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (juce::Colour (0xff5d6468).withAlpha (0.8f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    // Pointer.
    const auto p1 = centre.getPointOnCircumference (bodyR * 0.25f, angle);
    const auto p2 = centre.getPointOnCircumference (bodyR * 0.85f, angle);
    g.setColour (theme::textOnDark.withAlpha (enabled ? 1.0f : 0.4f));
    g.drawLine ({ p1, p2 }, 2.0f);
}

juce::Label* SampleXLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (theme::value (12.0f));
    l->setJustificationType (juce::Justification::centred);
    return l;
}

//==============================================================================
void SampleXLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f, 1.5f);
    const bool dark = isDarkKey (b);
    const bool on = b.getToggleState();
    const float corner = 4.0f;

    juce::Colour top, bottom, edge;

    if (on)
    {
        top = theme::ledAmber.brighter (0.05f);
        bottom = theme::ledAmber.darker (0.25f);
        edge = theme::brandCopper;
    }
    else if (dark)
    {
        top = theme::panelGraphite.brighter (0.18f);
        bottom = theme::panelGraphite.darker (0.25f);
        edge = theme::panelLine;
    }
    else
    {
        top = theme::padIvory.brighter (0.08f);
        bottom = theme::chassisShade;
        edge = theme::chassisEdge.darker (0.25f);
    }

    if (! b.isEnabled())
    {
        top = top.withMultipliedAlpha (0.5f);
        bottom = bottom.withMultipliedAlpha (0.5f);
    }

    if (highlighted && b.isEnabled())
    {
        top = top.brighter (0.06f);
        bottom = bottom.brighter (0.06f);
    }

    const float lift = down ? 0.5f : 1.5f;
    g.setColour (juce::Colours::black.withAlpha (dark ? 0.45f : 0.18f));
    g.fillRoundedRectangle (r.translated (0.0f, lift), corner);

    if (down)
        r = r.translated (0.0f, 1.0f);

    g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    g.setColour (edge.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

juce::Font SampleXLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return theme::label (juce::jlimit (11.0f, 16.0f, static_cast<float> (buttonHeight) * 0.5f));
}

void SampleXLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    const bool dark = isDarkKey (b);
    const bool on = b.getToggleState();
    // Lit keys are amber in both editions, so their text is always dark.
    auto colour = on ? juce::Colour (0xff2b2f31) : dark ? theme::textOnDark : theme::padText;

    if (! b.isEnabled())
        colour = colour.withMultipliedAlpha (0.45f);

    g.setColour (colour);
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawFittedText (b.getButtonText().toUpperCase(), b.getLocalBounds().reduced (4, 2).translated (0, down ? 1 : 0),
                      juce::Justification::centred, 1, 0.8f);
}

void SampleXLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const float side = juce::jmin (14.0f, static_cast<float> (b.getHeight()) - 4.0f);
    const auto led = juce::Rectangle<float> (2.0f, (static_cast<float> (b.getHeight()) - side) * 0.5f, side, side);
    const bool on = b.getToggleState();
    const float alpha = b.isEnabled() ? 1.0f : 0.4f;

    g.setColour (juce::Colours::black.withAlpha (0.3f * alpha));
    g.fillRoundedRectangle (led.translated (0.0f, 1.0f), 2.5f);

    if (on)
    {
        g.setColour (theme::ledAmber.withAlpha (0.25f * alpha)); // restrained glow
        g.fillRoundedRectangle (led.expanded (2.0f), 4.0f);
        g.setGradientFill (juce::ColourGradient (theme::ledAmber.withAlpha (alpha), led.getCentreX(), led.getY(),
                                                 theme::meterAmber.withAlpha (alpha), led.getCentreX(), led.getBottom(), false));
    }
    else
    {
        g.setColour (theme::ledOff.withAlpha (alpha));
    }

    g.fillRoundedRectangle (led, 2.5f);
    g.setColour (juce::Colours::black.withAlpha (0.35f * alpha));
    g.drawRoundedRectangle (led, 2.5f, 1.0f);

    auto text = b.findColour (juce::ToggleButton::textColourId);
    if (highlighted && b.isEnabled())
        text = text.brighter (0.1f);

    g.setColour (text.withMultipliedAlpha (alpha));
    g.setFont (theme::label (13.0f));
    g.drawFittedText (b.getButtonText().toUpperCase(), b.getLocalBounds().withTrimmedLeft (static_cast<int> (side) + 8),
                      juce::Justification::centredLeft, 1, 0.8f);
}

//==============================================================================
void SampleXLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (w), static_cast<float> (h)).reduced (0.5f);
    const float alpha = box.isEnabled() ? 1.0f : 0.45f;
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    // Up/down chevrons, as in the reference.
    const float cx = static_cast<float> (w) - 11.0f, cy = static_cast<float> (h) * 0.5f;
    juce::Path p;
    p.startNewSubPath (cx - 3.5f, cy - 1.5f); p.lineTo (cx, cy - 5.0f); p.lineTo (cx + 3.5f, cy - 1.5f);
    p.startNewSubPath (cx - 3.5f, cy + 1.5f); p.lineTo (cx, cy + 5.0f); p.lineTo (cx + 3.5f, cy + 1.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (alpha));
    g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font SampleXLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return theme::label (juce::jlimit (12.0f, 15.0f, static_cast<float> (box.getHeight()) * 0.55f));
}

void SampleXLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font SampleXLookAndFeel::getLabelFont (juce::Label& l)
{
    return theme::label (juce::jlimit (11.0f, 15.0f, static_cast<float> (l.getHeight()) * 0.75f));
}

juce::Font SampleXLookAndFeel::getPopupMenuFont() { return theme::label (15.0f, false); }

void SampleXLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (theme::panelWell);
    g.setColour (theme::panelLine);
    g.drawRect (0, 0, w, h);
}

void SampleXLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.setColour (theme::displayLcd);
    g.fillRoundedRectangle (0.0f, 0.0f, static_cast<float> (w), static_cast<float> (h), 4.0f);
    g.setColour (theme::panelLine);
    g.drawRoundedRectangle (0.5f, 0.5f, static_cast<float> (w) - 1.0f, static_cast<float> (h) - 1.0f, 4.0f, 1.0f);
    g.setColour (theme::textOnDark);
    g.setFont (theme::label (14.0f, false));
    g.drawFittedText (text, juce::Rectangle<int> (w, h).reduced (8, 4), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> SampleXLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const int w = juce::jmin (360, juce::GlyphArrangement::getStringWidthInt (theme::label (14.0f, false), text) + 20);
    const int lines = juce::jmax (1, (juce::GlyphArrangement::getStringWidthInt (theme::label (14.0f, false), text) + 20) / 360 + 1);
    const int h = 10 + lines * 18;
    return juce::Rectangle<int> (pos.x + 12, pos.y + 16, w, h).constrainedWithin (parent);
}

} // namespace samplex
