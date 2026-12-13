#include "ContextBar.h"

#include "Theme.h"

namespace samplex
{

ContextBar::ContextBar (SampleXProcessor& p) : processor (p)
{
    pitch.setRange (-48.0, 48.0, 0.01);
    pitch.setDoubleClickReturnValue (true, 0.0);
    pitch.textFromValueFunction = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 2) + " st"; };
    pitch.setTooltip ("Pitch of this cue in semitones (drag up/down, double-click = 0). Global pitch: bottom left.");
    pitch.onValueChange = [this] { apply ([this] (auto& pb) { pb.pitchSemitones = static_cast<float> (pitch.getValue()); }); };

    fine.setRange (-100.0, 100.0, 1.0);
    fine.setDoubleClickReturnValue (true, 0.0);
    fine.textFromValueFunction = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " c"; };
    fine.onValueChange = [this] { apply ([this] (auto& pb) { pb.fineCents = static_cast<float> (fine.getValue()); }); };

    length.setRange (0.25, 4.0, 0.01);
    length.setSkewFactorFromMidPoint (1.0);
    length.setDoubleClickReturnValue (true, 1.0);
    length.textFromValueFunction = [] (double v) { return juce::String (v, 2) + " x"; };
    length.setTooltip ("Elastic length: 1.00 x = original, 2.00 x = twice as long at the same pitch.");
    length.onValueChange = [this] { apply ([this] (auto& pb) { pb.stretch = static_cast<float> (length.getValue()); }); };

    beats.setRange (0.25, 64.0, 0.25);
    beats.setSkewFactorFromMidPoint (4.0);
    beats.setDoubleClickReturnValue (true, 4.0);
    beats.textFromValueFunction = [] (double v)
    {
        const bool whole = std::abs (v - std::round (v)) < 1e-9;
        return juce::String (v, whole ? 0 : 2) + (std::abs (v - 1.0) < 1e-9 ? " beat" : " beats");
    };
    beats.setTooltip ("Sync: the cue lasts this many beats at the host tempo (120 BPM without a host).");
    beats.onValueChange = [this] { apply ([this] (auto& pb) { pb.syncBeats = static_cast<float> (beats.getValue()); }); };

    timeBox.addItemList ({ "Tape", "Elastic", "Sync" }, 1);
    timeBox.setTooltip ("Tape: pitch and length change together. Elastic: independent pitch and length. "
                        "Sync: the cue follows the host tempo.");
    timeBox.setWantsKeyboardFocus (false);
    timeBox.onChange = [this] { apply ([this] (auto& pb) { pb.timeMode = static_cast<core::TimeMode> (timeBox.getSelectedId() - 1); }); };

    const auto setupKnob = [this] (juce::Slider& k, double min, double max, double step, double def, double mid, const juce::String& suffix)
    {
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.setRange (min, max, step);
        if (mid > 0.0)
            k.setSkewFactorFromMidPoint (mid);
        k.setDoubleClickReturnValue (true, def);
        k.setTextValueSuffix (suffix);
        k.setPopupDisplayEnabled (true, true, nullptr);
        k.setWantsKeyboardFocus (false);
        addAndMakeVisible (k);
    };
    setupKnob (attack, 0.5, 2000.0, 0.1, 1.0, 50.0, " ms");
    setupKnob (decay, 0.0, 5000.0, 0.1, 0.0, 200.0, " ms");
    setupKnob (sustain, 0.0, 100.0, 1.0, 100.0, 0.0, " %");
    setupKnob (release, 1.0, 5000.0, 0.1, 15.0, 100.0, " ms");
    attack.setTooltip ("Attack");
    decay.setTooltip ("Decay");
    sustain.setTooltip ("Sustain level");
    release.setTooltip ("Release");
    attack.onValueChange = [this] { apply ([this] (auto& pb) { pb.attackMs = static_cast<float> (attack.getValue()); }); };
    decay.onValueChange = [this] { apply ([this] (auto& pb) { pb.decayMs = static_cast<float> (decay.getValue()); }); };
    sustain.onValueChange = [this] { apply ([this] (auto& pb) { pb.sustain = static_cast<float> (sustain.getValue() / 100.0); }); };
    release.onValueChange = [this] { apply ([this] (auto& pb) { pb.releaseMs = static_cast<float> (release.getValue()); }); };

    for (auto* s : { static_cast<juce::Slider*> (&pitch), static_cast<juce::Slider*> (&fine), static_cast<juce::Slider*> (&length),
                     static_cast<juce::Slider*> (&beats), &attack, &decay, &sustain, &release })
        gesture (*s);

    for (auto* c : { static_cast<juce::Component*> (&pitch), static_cast<juce::Component*> (&fine), static_cast<juce::Component*> (&timeBox),
                     static_cast<juce::Component*> (&length), static_cast<juce::Component*> (&beats) })
        addAndMakeVisible (c);

    labels = { { &pitch, "Pitch" }, { &fine, "Fine" }, { &timeBox, "Time" }, { &length, "Length" }, { &beats, "Length" },
               { &attack, "A" }, { &decay, "D" }, { &sustain, "S" }, { &release, "R" } };
    refresh();
}

void ContextBar::gesture (juce::Slider& s)
{
    s.onDragStart = [this] { processor.beginCueEditGesture(); };
    s.onDragEnd = [this] { processor.endCueEditGesture(); };
}

void ContextBar::apply (const std::function<void (core::CuePlayback&)>& change)
{
    if (updating)
        return;
    const auto* cue = processor.getCues().find (shownCue);
    if (cue == nullptr)
        return;
    auto pb = cue->playback;
    change (pb);
    pb.sanitise();
    processor.setCuePlayback (shownCue, pb);
}

void ContextBar::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    shownCue = processor.getSelectedCue();
    const auto* cue = processor.getCues().find (shownCue);
    const bool enabled = cue != nullptr && ! cue->locked;

    for (auto* c : getChildren())
        c->setEnabled (enabled);

    const auto pb = cue != nullptr ? cue->playback : core::CuePlayback {};
    const auto set = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown()) s.setValue (v, juce::dontSendNotification); };
    set (pitch, pb.pitchSemitones);
    set (fine, pb.fineCents);
    set (length, pb.stretch);
    set (beats, pb.syncBeats);
    set (attack, pb.attackMs);
    set (decay, pb.decayMs);
    set (sustain, pb.sustain * 100.0);
    set (release, pb.releaseMs);
    timeBox.setSelectedId (static_cast<int> (pb.timeMode) + 1, juce::dontSendNotification);
    length.setVisible (pb.timeMode != core::TimeMode::sync);
    beats.setVisible (pb.timeMode == core::TimeMode::sync);
    length.setEnabled (enabled && pb.timeMode == core::TimeMode::elastic);
    repaint();
}

void ContextBar::paint (juce::Graphics& g)
{
    g.setFont (theme::label (12.5f));
    for (auto& [comp, text] : labels)
    {
        if (! comp->isVisible())
            continue;
        g.setColour (theme::textOnDarkMuted.withAlpha (comp->isEnabled() ? 1.0f : 0.55f));
        const auto b = comp->getBounds();
        g.drawText (text.toUpperCase(), b.withY (b.getY() >= 60 ? b.getY() - 18 : 0).withHeight (18), text.length() == 1 ? juce::Justification::centred : juce::Justification::centredLeft);
    }

    if (processor.getCues().find (shownCue) == nullptr)
    {
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (12.0f, false));
        g.drawText ("Select a cue to edit it", getLocalBounds().removeFromBottom (14), juce::Justification::centredLeft);
    }
}

void ContextBar::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (20);
    auto row = r.removeFromTop (30);

    pitch.setBounds (row.removeFromLeft (112));
    row.removeFromLeft (12);
    fine.setBounds (row.removeFromLeft (86));
    row.removeFromLeft (12);
    timeBox.setBounds (row.removeFromLeft (100));
    row.removeFromLeft (12);
    length.setBounds (row.removeFromLeft (104));
    beats.setBounds (length.getBounds());
    row.removeFromLeft (16);

    // ADSR knobs, labels above (drawn in paint). Narrow (MORE overlay): a second row.
    if (getHeight() >= 140)
    {
        auto knobs = getLocalBounds().withTrimmedTop (78).withHeight (juce::jmin (64, getHeight() - 78));
        const int w = juce::jmin (90, knobs.getWidth() / 4);
        for (auto* k : { &attack, &decay, &sustain, &release })
            k->setBounds (knobs.removeFromLeft (w).reduced (8, 0));
        return;
    }
    auto knobs = getLocalBounds().withLeft (row.getX());
    const int w = juce::jmin (52, knobs.getWidth() / 4);
    for (auto* k : { &attack, &decay, &sustain, &release })
        k->setBounds (knobs.removeFromLeft (w).withTrimmedTop (16).reduced (3, 0));
}

} // namespace samplex
