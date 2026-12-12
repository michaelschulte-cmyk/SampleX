#include "CuePanel.h"
#include "LookAndFeel.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

CuePanel::CuePanel (SampleXProcessor& p) : processor (p)
{
    setupCombo (modeBox, {});
    inlineLabels.emplace_back (&modeBox, "Mode");
    modeBox.addItemList ({ "Gate", "One-Shot", "Toggle", "Loop (hold)", "Loop (toggle)" }, 1);
    modeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.mode = static_cast<core::PlayMode> (modeBox.getSelectedId() - 1); }); };

    setupCombo (loopBox, {});
    inlineLabels.emplace_back (&loopBox, "Loop");
    loopBox.addItemList ({ "Forward", "Ping-Pong" }, 1);
    loopBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.loopDirection = static_cast<core::LoopDirection> (loopBox.getSelectedId() - 1); }); };

    setupCombo (timeBox, {});
    inlineLabels.emplace_back (&timeBox, "Time");
    timeBox.addItemList ({ "Tape", "Elastic", "Sync" }, 1);
    timeBox.setTooltip ("Tape: pitch and length change together. Elastic: independent pitch and length. "
                        "Sync: the cue lasts a number of beats at the host tempo.");
    timeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.timeMode = static_cast<core::TimeMode> (timeBox.getSelectedId() - 1); }); };

    for (auto* bar : { &stretchBar, &beatsBar })
    {
        bar->setWantsKeyboardFocus (false);
        bar->setColour (juce::Slider::trackColourId, theme::brandCopper.withAlpha (0.55f));
        bar->setColour (juce::Slider::backgroundColourId, theme::displayLcd);
        bar->onDragStart = [this] { processor.beginCueEditGesture(); };
        bar->onDragEnd = [this] { processor.endCueEditGesture(); };
        addAndMakeVisible (*bar);
        inlineLabels.emplace_back (bar, "Length");
    }

    stretchBar.setRange (0.25, 4.0, 0.01);
    stretchBar.setSkewFactorFromMidPoint (1.0);
    stretchBar.setDoubleClickReturnValue (true, 1.0);
    stretchBar.textFromValueFunction = [] (double v) { return juce::String (v, 2) + " x"; };
    stretchBar.setTooltip ("Elastic length: 1.00 x = original, 2.00 x = twice as long (same pitch).");
    stretchBar.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.stretch = static_cast<float> (stretchBar.getValue()); }); };

    beatsBar.setRange (0.25, 64.0, 0.25);
    beatsBar.setSkewFactorFromMidPoint (4.0);
    beatsBar.setDoubleClickReturnValue (true, 4.0);
    beatsBar.textFromValueFunction = [] (double v)
    {
        const bool whole = std::abs (v - std::round (v)) < 1e-9;
        return juce::String (v, whole ? 0 : 2) + (std::abs (v - 1.0) < 1e-9 ? " beat" : " beats");
    };
    beatsBar.setTooltip ("Sync length in beats at the host tempo.");
    beatsBar.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.syncBeats = static_cast<float> (beatsBar.getValue()); }); };

    setupCombo (chokeBox, "Choke");
    chokeBox.addItem ("Off", 1);
    for (int g = 1; g <= 16; ++g)
        chokeBox.addItem ("Group " + juce::String (g), g + 1);
    chokeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.chokeGroup = chokeBox.getSelectedId() - 1; }); };

    setupCombo (noteBox, "Note");
    noteBox.addItem ("None", 1);
    for (int n = 0; n < 128; ++n)
        noteBox.addItem (noteName (n), n + 2);
    noteBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiNote = noteBox.getSelectedId() - 2; }); };

    setupCombo (channelBox, "Channel");
    channelBox.addItem ("Any", 1);
    for (int c = 1; c <= 16; ++c)
        channelBox.addItem ("Ch " + juce::String (c), c + 1);
    channelBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiChannel = channelBox.getSelectedId() - 1; }); };

    for (auto* b : { &reverseButton, &monoButton, &chromaticButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }

    reverseButton.setTooltip ("Play the cue backwards, from its end.");
    monoButton.setTooltip ("A new hit fades out the previous hit of this cue.");
    chromaticButton.setTooltip ("Play this cue chromatically in the Chromatic and Hybrid key modes; its note is the root key.");
    chromaticButton.onClick = [this]
    {
        if (! updating)
            processor.setChromaticCue (chromaticButton.getToggleState() ? shownCue : core::CueId {});
    };

    learnButton.setTooltip ("Press, then play a MIDI key or pad: that key plays this cue.");
    learnButton.setWantsKeyboardFocus (false);
    SampleXLookAndFeel::setDarkKey (learnButton);
    learnButton.onClick = [this] { processor.armLearn (processor.getLearnTarget() == shownCue ? core::CueId {} : shownCue); };
    addAndMakeVisible (learnButton);

    reverseButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.reverse = reverseButton.getToggleState(); }); };
    monoButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.mono = monoButton.getToggleState(); }); };

    setupKnob (pitch, "Pitch", -48.0, 48.0, 1.0, 0.0, " st", true);
    setupKnob (fine, "Fine", -100.0, 100.0, 1.0, 0.0, " ct", true);
    setupKnob (gain, "Gain", -60.0, 12.0, 0.1, 0.0, " dB");
    setupKnob (pan, "Pan", -1.0, 1.0, 0.01, 0.0, {});
    setupKnob (attack, "Attack", 0.5, 2000.0, 0.1, 1.0, " ms");
    setupKnob (release, "Release", 1.0, 5000.0, 0.1, 15.0, " ms");
    setupKnob (xfade, "X-Fade", 0.0, 500.0, 0.1, 5.0, " ms");
    setupKnob (velocity, "Velocity", 0.0, 100.0, 1.0, 100.0, " %");

    attack.slider.setSkewFactorFromMidPoint (50.0);
    release.slider.setSkewFactorFromMidPoint (100.0);
    xfade.slider.setSkewFactorFromMidPoint (20.0);

    pitch.slider.onValueChange = [this] { repaint (pitchValueArea); apply ([this] (core::CuePlayback& pb) { pb.pitchSemitones = static_cast<float> (pitch.slider.getValue()); }); };
    fine.slider.onValueChange = [this] { repaint (fineValueArea); apply ([this] (core::CuePlayback& pb) { pb.fineCents = static_cast<float> (fine.slider.getValue()); }); };
    gain.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.gainDb = static_cast<float> (gain.slider.getValue()); }); };
    pan.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.pan = static_cast<float> (pan.slider.getValue()); }); };
    attack.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.attackMs = static_cast<float> (attack.slider.getValue()); }); };
    release.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.releaseMs = static_cast<float> (release.slider.getValue()); }); };
    xfade.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.loopCrossfadeMs = static_cast<float> (xfade.slider.getValue()); }); };
    velocity.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.velocitySensitivity = static_cast<float> (velocity.slider.getValue() / 100.0); }); };

    refresh();
}

juce::String CuePanel::noteName (int note)
{
    // C3 = 60 convention (as in many DAWs; hosts differ, see docs/MIDI_MAPPING.md).
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 2) + " (" + juce::String (note) + ")";
}

void CuePanel::setupKnob (Knob& k, const juce::String& name, double min, double max, double step, double def, const juce::String& suffix, bool big)
{
    k.name = name;
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, def);
    k.slider.setTextValueSuffix (suffix);
    k.slider.setTextBoxStyle (big ? juce::Slider::NoTextBox : juce::Slider::TextBoxBelow, false, 70, 16);
    k.slider.setWantsKeyboardFocus (false);
    k.slider.onDragStart = [this] { processor.beginCueEditGesture(); };
    k.slider.onDragEnd = [this] { processor.endCueEditGesture(); };
    addAndMakeVisible (k.slider);
}

void CuePanel::setupCombo (juce::ComboBox& box, const juce::String& name)
{
    box.setWantsKeyboardFocus (false);
    addAndMakeVisible (box);

    if (name.isNotEmpty())
        comboLabels.emplace_back (&box, name);
}

void CuePanel::apply (const std::function<void (core::CuePlayback&)>& change)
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

juce::String CuePanel::formatTime (core::SamplePosition pos) const
{
    const auto* cue = processor.getCues().find (shownCue);
    const auto* slot = cue != nullptr ? processor.getSources().find (cue->source) : nullptr;

    if (slot == nullptr || slot->asset == nullptr)
        return juce::String (pos);

    const double seconds = static_cast<double> (pos) / slot->asset->sampleRate();
    const int minutes = static_cast<int> (seconds / 60.0);
    return juce::String (minutes).paddedLeft ('0', 2) + ":" + juce::String (seconds - minutes * 60.0, 3).paddedLeft ('0', 6);
}

void CuePanel::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    shownCue = processor.getSelectedCue();
    const auto* cue = processor.getCues().find (shownCue);
    const bool enabled = cue != nullptr && ! cue->locked;

    for (auto* c : getChildren())
    {
        c->setVisible (cue != nullptr);
        c->setEnabled (enabled);
    }

    repaint();

    if (cue == nullptr)
        return;

    const auto& pb = cue->playback;
    modeBox.setSelectedId (static_cast<int> (pb.mode) + 1, juce::dontSendNotification);
    loopBox.setSelectedId (static_cast<int> (pb.loopDirection) + 1, juce::dontSendNotification);
    chokeBox.setSelectedId (pb.chokeGroup + 1, juce::dontSendNotification);
    noteBox.setSelectedId (pb.midiNote + 2, juce::dontSendNotification);
    channelBox.setSelectedId (pb.midiChannel + 1, juce::dontSendNotification);
    reverseButton.setToggleState (pb.reverse, juce::dontSendNotification);
    monoButton.setToggleState (pb.mono, juce::dontSendNotification);
    chromaticButton.setToggleState (processor.getChromaticCue() == shownCue, juce::dontSendNotification);
    chromaticButton.setEnabled (true);
    const bool learning = processor.getLearnTarget() == shownCue;
    learnButton.setToggleState (learning, juce::dontSendNotification);
    learnButton.setButtonText (learning ? "Press key" : "Learn");
    pitch.slider.setValue (pb.pitchSemitones, juce::dontSendNotification);
    fine.slider.setValue (pb.fineCents, juce::dontSendNotification);
    gain.slider.setValue (pb.gainDb, juce::dontSendNotification);
    pan.slider.setValue (pb.pan, juce::dontSendNotification);
    attack.slider.setValue (pb.attackMs, juce::dontSendNotification);
    release.slider.setValue (pb.releaseMs, juce::dontSendNotification);
    xfade.slider.setValue (pb.loopCrossfadeMs, juce::dontSendNotification);
    velocity.slider.setValue (pb.velocitySensitivity * 100.0, juce::dontSendNotification);
    timeBox.setSelectedId (static_cast<int> (pb.timeMode) + 1, juce::dontSendNotification);
    stretchBar.setValue (pb.stretch, juce::dontSendNotification);
    beatsBar.setValue (pb.syncBeats, juce::dontSendNotification);
    stretchBar.setVisible (pb.timeMode != core::TimeMode::sync);
    beatsBar.setVisible (pb.timeMode == core::TimeMode::sync);
    stretchBar.setEnabled (enabled && pb.timeMode == core::TimeMode::elastic);

    const bool looping = pb.mode == core::PlayMode::loopHold || pb.mode == core::PlayMode::loopToggle;
    loopBox.setEnabled (enabled && looping);
    xfade.slider.setEnabled (enabled && looping);
}

void CuePanel::paint (juce::Graphics& g)
{
    const auto* cue = processor.getCues().find (shownCue);

    if (cue == nullptr)
    {
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (16.0f, false));
        g.drawText ("Select a cue (click its bar or a pad) to edit how it plays.", getLocalBounds(), juce::Justification::centred);
        return;
    }

    // Separators between groups.
    g.setColour (theme::panelLine);
    for (int x : separators)
        g.drawVerticalLine (x, 10.0f, static_cast<float> (getHeight() - 10));

    // Cue info: colour tag, name, start/end.
    auto info = infoArea;
    auto title = info.removeFromTop (22);
    const auto colour = juce::Colour (cue->colourArgb);
    auto tag = title.removeFromLeft (40).withSizeKeepingCentre (38, 18).toFloat();
    g.setColour (colour);
    g.fillRoundedRectangle (tag, 3.0f);
    g.setColour (theme::displayLcd);
    g.setFont (theme::label (13.0f));
    g.drawText ("C" + juce::String (cue->id.value).paddedLeft ('0', 2), tag, juce::Justification::centred);
    title.removeFromLeft (8);
    g.setColour (theme::textOnDark);
    g.setFont (theme::label (15.0f));
    g.drawText ((cue->name.empty() ? "CUE " + juce::String (cue->id.value) : juce::String (cue->name).toUpperCase())
                    + (cue->locked ? "  (LOCKED)" : ""), title, juce::Justification::centredLeft, true);

    info.removeFromTop (8);
    for (auto [labelText, pos] : { std::pair<const char*, core::SamplePosition> { "START", cue->range.start }, { "END", cue->range.end } })
    {
        auto row = info.removeFromTop (26);
        info.removeFromTop (6);
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (13.0f));
        g.drawText (labelText, row.removeFromLeft (46), juce::Justification::centredLeft);
        g.setColour (theme::displayLcd);
        g.fillRoundedRectangle (row.toFloat(), 3.0f);
        g.setColour (theme::textOnDark);
        g.setFont (theme::value (14.0f));
        g.drawText (formatTime (pos), row.reduced (8, 0), juce::Justification::centredLeft);
    }

    // Big values beside Pitch and Fine Tune (as in the reference).
    auto drawBig = [&g] (juce::Rectangle<int> area, const juce::String& name, const juce::String& valueText, const juce::String& unit)
    {
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (13.0f));
        g.drawText (name.toUpperCase(), area.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (theme::textOnDark);
        g.setFont (theme::value (22.0f));
        g.drawText (valueText, area.removeFromTop (28), juce::Justification::centredLeft);
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (12.0f, false));
        g.drawText (unit, area.removeFromTop (16), juce::Justification::centredLeft);
    };

    const auto signedText = [] (double v, int decimals) { return (v > 0.0 ? "+" : "") + juce::String (v, decimals); };
    drawBig (pitchValueArea, pitch.name, signedText (pitch.slider.getValue(), 2), "semitones");
    drawBig (fineValueArea, fine.name, signedText (fine.slider.getValue(), 0), "cents");

    // Labels above small knobs and combo boxes.
    g.setFont (theme::label (13.0f));
    for (auto* k : { &gain, &pan, &attack, &release, &xfade, &velocity })
    {
        g.setColour (theme::textOnDarkMuted.withAlpha (k->slider.isEnabled() ? 1.0f : 0.5f));
        g.drawText (k->name.toUpperCase(), k->labelArea, juce::Justification::centred);
    }

    for (auto& [comp, name] : inlineLabels)
    {
        if (! comp->isVisible())
            continue;
        g.setColour (theme::textOnDarkMuted.withAlpha (comp->isEnabled() ? 1.0f : 0.5f));
        g.drawText (name.toUpperCase(), comp->getBounds().withX (comp->getX() - 52).withWidth (48), juce::Justification::centredLeft);
    }

    for (auto& [box, name] : comboLabels)
    {
        g.setColour (theme::textOnDarkMuted.withAlpha (box->isEnabled() ? 1.0f : 0.5f));
        g.drawText (name.toUpperCase(), box->getBounds().translated (0, -17).withHeight (16), juce::Justification::centredLeft);
    }
}

void CuePanel::resized()
{
    auto area = getLocalBounds().reduced (0, 10);
    separators.clear();
    auto gap = [&area, this]
    {
        separators.push_back (area.getX() + 9);
        area.removeFromLeft (18);
    };

    // 1. Cue info.
    infoArea = area.removeFromLeft (170).withTrimmedLeft (6);
    gap();

    // 2. Pitch and fine tune: knob + big value.
    {
        auto col = area.removeFromLeft (200);
        auto pitchArea = col.removeFromLeft (106);
        pitch.slider.setBounds (pitchArea.removeFromLeft (56).withSizeKeepingCentre (56, 56));
        pitchValueArea = pitchArea.withTrimmedLeft (6).withSizeKeepingCentre (pitchArea.getWidth() - 6, 64);
        fine.slider.setBounds (col.removeFromLeft (44).withSizeKeepingCentre (44, 44));
        fineValueArea = col.withTrimmedLeft (6).withSizeKeepingCentre (col.getWidth() - 6, 64);
    }
    gap();

    // 3. Mode and loop direction.
    {
        auto col = area.removeFromLeft (178).withTrimmedLeft (52);
        col = col.withSizeKeepingCentre (col.getWidth(), 4 * 25 + 3 * 4);
        for (auto* c : std::initializer_list<juce::Component*> { &modeBox, &loopBox, &timeBox })
        {
            c->setBounds (col.removeFromTop (25));
            col.removeFromTop (4);
        }
        stretchBar.setBounds (col.removeFromTop (25));
        beatsBar.setBounds (stretchBar.getBounds());
    }
    gap();

    // 4. Small knobs.
    {
        auto col = area.removeFromLeft (276);
        const int w = col.getWidth() / 6;

        for (auto* k : { &gain, &pan, &attack, &release, &xfade, &velocity })
        {
            auto c = col.removeFromLeft (w);
            k->labelArea = c.removeFromTop (18);
            k->slider.setBounds (c.withSizeKeepingCentre (w, 80));
        }
    }
    gap();

    // 5. Mapping and switches.
    {
        auto col = area.withTrimmedRight (6);
        col.removeFromTop (17);
        auto row1 = col.removeFromTop (26);
        noteBox.setBounds (row1.removeFromLeft (116));
        row1.removeFromLeft (6);
        learnButton.setBounds (row1.removeFromLeft (80));
        row1.removeFromLeft (10);
        channelBox.setBounds (row1);

        col.removeFromTop (22);
        auto row2 = col.removeFromTop (26);
        chokeBox.setBounds (row2.removeFromLeft (116));
        row2.removeFromLeft (10);
        reverseButton.setBounds (row2.removeFromLeft (80));
        monoButton.setBounds (row2.removeFromLeft (62));
        chromaticButton.setBounds (row2);
    }
}

} // namespace samplex
