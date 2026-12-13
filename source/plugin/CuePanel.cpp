#include "CuePanel.h"
#include "LookAndFeel.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

CuePanel::CuePanel (SampleXProcessor& p) : processor (p)
{
    modeBox.addItemList ({ "Gate", "One-Shot", "Toggle", "Loop (hold)", "Loop (toggle)" }, 1);
    modeBox.setTooltip ("Gate: plays while held. One-Shot: plays to the end. Toggle: press to start, again to stop. Loop: loops while held or until pressed again.");
    modeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.mode = static_cast<core::PlayMode> (modeBox.getSelectedId() - 1); }); };

    loopBox.addItemList ({ "Forward", "Ping-Pong" }, 1);
    loopBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.loopDirection = static_cast<core::LoopDirection> (loopBox.getSelectedId() - 1); }); };

    chokeBox.addItem ("Off", 1);
    for (int g = 1; g <= 16; ++g)
        chokeBox.addItem ("Group " + juce::String (g), g + 1);
    chokeBox.setTooltip ("Cues in the same choke group cut each other off (e.g. open and closed hi-hat).");
    chokeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.chokeGroup = chokeBox.getSelectedId() - 1; }); };

    noteBox.addItem ("None", 1);
    for (int n = 0; n < 128; ++n)
        noteBox.addItem (noteName (n), n + 2);
    noteBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiNote = noteBox.getSelectedId() - 2; }); };

    channelBox.addItem ("Any", 1);
    for (int c = 1; c <= 16; ++c)
        channelBox.addItem ("Ch " + juce::String (c), c + 1);
    channelBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiChannel = channelBox.getSelectedId() - 1; }); };

    for (auto* c : { &modeBox, &loopBox, &chokeBox, &noteBox, &channelBox })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (*c);
    }

    for (auto* b : { &reverseButton, &monoButton, &chromaticButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setColour (juce::ToggleButton::textColourId, theme::textGraphite);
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
    reverseButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.reverse = reverseButton.getToggleState(); }); };
    monoButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.mono = monoButton.getToggleState(); }); };

    learnButton.setTooltip ("Press, then play a MIDI key or pad: that key plays this cue.");
    learnButton.setWantsKeyboardFocus (false);
    learnButton.onClick = [this] { processor.armLearn (processor.getLearnTarget() == shownCue ? core::CueId {} : shownCue); };
    addAndMakeVisible (learnButton);

    setupKnob (gain, "Volume", -60.0, 12.0, 0.1, 0.0);
    gain.format = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; };
    setupKnob (pan, "Pan", -1.0, 1.0, 0.01, 0.0);
    pan.format = [] (double v)
    {
        if (std::abs (v) < 0.005) return juce::String ("C");
        return (v < 0.0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (v) * 100.0));
    };
    setupKnob (velocity, "Velocity", 0.0, 100.0, 1.0, 100.0);
    velocity.format = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    velocity.slider.setTooltip ("How much the hit strength changes the volume (0 % = always full).");
    setupKnob (xfade, "Loop X-Fade", 0.0, 500.0, 0.1, 5.0);
    xfade.slider.setSkewFactorFromMidPoint (20.0);
    xfade.format = [] (double v) { return juce::String (v, 1) + " ms"; };

    gain.slider.onValueChange = [this] { repaint(); apply ([this] (core::CuePlayback& pb) { pb.gainDb = static_cast<float> (gain.slider.getValue()); }); };
    pan.slider.onValueChange = [this] { repaint(); apply ([this] (core::CuePlayback& pb) { pb.pan = static_cast<float> (pan.slider.getValue()); }); };
    velocity.slider.onValueChange = [this] { repaint(); apply ([this] (core::CuePlayback& pb) { pb.velocitySensitivity = static_cast<float> (velocity.slider.getValue() / 100.0); }); };
    xfade.slider.onValueChange = [this] { repaint(); apply ([this] (core::CuePlayback& pb) { pb.loopCrossfadeMs = static_cast<float> (xfade.slider.getValue()); }); };

    labels = { { &modeBox, "Mode" }, { &loopBox, "Loop" }, { &noteBox, "Note" }, { &channelBox, "Channel" }, { &chokeBox, "Choke" } };
    refresh();
}

void CuePanel::setupKnob (Knob& k, const juce::String& name, double min, double max, double step, double def)
{
    k.name = name;
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, def);
    k.slider.setWantsKeyboardFocus (false);
    k.slider.onDragStart = [this] { processor.beginCueEditGesture(); };
    k.slider.onDragEnd = [this] { processor.endCueEditGesture(); };
    addAndMakeVisible (k.slider);
}

juce::String CuePanel::noteName (int note)
{
    // C3 = 60 convention (as in many DAWs; hosts differ, see docs/MIDI_MAPPING.md).
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 2) + " (" + juce::String (note) + ")";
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
    const auto set = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown()) s.setValue (v, juce::dontSendNotification); };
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
    set (gain.slider, pb.gainDb);
    set (pan.slider, pb.pan);
    set (velocity.slider, pb.velocitySensitivity * 100.0);
    set (xfade.slider, pb.loopCrossfadeMs);

    const bool looping = pb.mode == core::PlayMode::loopHold || pb.mode == core::PlayMode::loopToggle;
    loopBox.setEnabled (enabled && looping);
    xfade.slider.setEnabled (enabled && looping);
}

void CuePanel::paint (juce::Graphics& g)
{
    // Section title with a rule, like the reference.
    auto title = getLocalBounds().removeFromTop (22);
    g.setColour (theme::textGraphite);
    g.setFont (theme::label (17.0f));
    g.drawText ("PAD PARAMETERS", title, juce::Justification::centredLeft);
    g.setColour (theme::chassisEdge.darker (0.2f));
    g.drawHorizontalLine (title.getCentreY(), static_cast<float> (title.getX() + 150), static_cast<float> (title.getRight()));

    const auto* cue = processor.getCues().find (shownCue);

    if (cue == nullptr)
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::label (14.0f, false));
        g.drawFittedText ("Select a cue (click a pad or a cue in the waveform) to edit how it plays.",
                          getLocalBounds().withTrimmedTop (40).reduced (4, 0), juce::Justification::topLeft, 3);
        return;
    }

    // Header: colour tag, name, note.
    auto header = headerArea;
    const auto colour = juce::Colour (cue->colourArgb);
    auto tag = header.removeFromLeft (40).withSizeKeepingCentre (38, 18).toFloat();
    g.setColour (colour);
    g.fillRoundedRectangle (tag, 3.0f);
    g.setColour (theme::displayLcd);
    g.setFont (theme::label (13.0f));
    g.drawText (juce::String (cue->id.value).paddedLeft ('0', 2), tag, juce::Justification::centred);
    header.removeFromLeft (8);
    g.setColour (theme::textGraphite);
    g.setFont (theme::label (15.0f));
    g.drawText ((cue->name.empty() ? "CUE " + juce::String (cue->id.value) : juce::String (cue->name).toUpperCase())
                    + (cue->locked ? "  (LOCKED)" : ""), header, juce::Justification::centredLeft, true);

    // Knob labels and values beside the knobs.
    for (auto* k : { &gain, &pan, &velocity, &xfade })
    {
        auto t = k->textArea;
        const float a = k->slider.isEnabled() ? 1.0f : 0.5f;
        g.setColour (theme::textGraphite.withAlpha (a));
        g.setFont (theme::label (14.0f));
        g.drawText (k->name.toUpperCase(), t.removeFromTop (t.getHeight() / 2), juce::Justification::bottomLeft);
        g.setColour (theme::textMuted.withAlpha (a));
        g.setFont (theme::value (13.0f));
        g.drawText (k->format (k->slider.getValue()), t, juce::Justification::topLeft);
    }

    // Start / end.
    for (auto [area, labelText, pos] : { std::tuple<juce::Rectangle<int>, const char*, core::SamplePosition> { startArea, "START", cue->range.start },
                                          { endArea, "END", cue->range.end } })
    {
        auto t = area;
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (14.0f));
        g.drawText (labelText, t.removeFromTop (t.getHeight() / 2), juce::Justification::bottomLeft);
        g.setColour (theme::textMuted);
        g.setFont (theme::value (13.0f));
        g.drawText (formatTime (pos), t, juce::Justification::topLeft);
    }

    g.setFont (theme::label (12.0f));
    for (auto& [comp, text] : labels)
    {
        g.setColour (theme::textMuted.withAlpha (comp->isEnabled() ? 1.0f : 0.5f));
        g.drawText (text.toUpperCase(), comp->getBounds().translated (0, -15).withHeight (14), juce::Justification::centredLeft);
    }
}

void CuePanel::resized()
{
    if (getWidth() > 480)
    {
        // Wide (MORE overlay): knobs in one row, then start/end and switches, then the boxes.
        auto r = getLocalBounds();
        r.removeFromTop (26);
        headerArea = r.removeFromTop (22);
        r.removeFromTop (6);
        auto knobs = r.removeFromTop (50);
        const int kw = knobs.getWidth() / 4;
        for (auto* k : { &gain, &pan, &velocity, &xfade })
        {
            auto c = knobs.removeFromLeft (kw);
            k->slider.setBounds (c.removeFromLeft (50));
            k->textArea = c.withTrimmedLeft (6);
        }
        r.removeFromTop (4);
        auto row = r.removeFromTop (34);
        startArea = row.removeFromLeft (kw).withTrimmedLeft (4);
        endArea = row.removeFromLeft (kw).withTrimmedLeft (4);
        auto toggles = row.reduced (0, 5);
        const int tw = toggles.getWidth() / 3;
        reverseButton.setBounds (toggles.removeFromLeft (tw));
        monoButton.setBounds (toggles.removeFromLeft (tw));
        chromaticButton.setBounds (toggles);
        r.removeFromTop (4);

        auto boxes = [&] (std::initializer_list<juce::Component*> comps)
        {
            r.removeFromTop (15);
            auto line = r.removeFromTop (26);
            const int w = (line.getWidth() - 8 * 3) / 4;
            for (auto* c : comps)
            {
                c->setBounds (line.removeFromLeft (w));
                line.removeFromLeft (8);
            }
            r.removeFromTop (3);
        };
        boxes ({ &modeBox, &loopBox, &noteBox, &learnButton });
        boxes ({ &channelBox, &chokeBox });
        return;
    }

    auto r = getLocalBounds();
    r.removeFromTop (26);
    headerArea = r.removeFromTop (22);
    r.removeFromTop (6);

    const int half = r.getWidth() / 2;
    auto knobRow = [&] (Knob& left, Knob& right)
    {
        auto row = r.removeFromTop (50);
        auto a = row.removeFromLeft (half);
        left.slider.setBounds (a.removeFromLeft (50));
        left.textArea = a.withTrimmedLeft (6);
        right.slider.setBounds (row.removeFromLeft (50));
        right.textArea = row.withTrimmedLeft (6);
        r.removeFromTop (4);
    };

    knobRow (gain, pan);
    {
        auto row = r.removeFromTop (34);
        startArea = row.removeFromLeft (half).withTrimmedLeft (8);
        endArea = row.withTrimmedLeft (8);
        r.removeFromTop (4);
    }
    knobRow (velocity, xfade);

    auto comboRow = [&] (juce::Component& a, juce::Component& b)
    {
        r.removeFromTop (15);
        auto row = r.removeFromTop (26);
        a.setBounds (row.removeFromLeft (half - 4));
        row.removeFromLeft (8);
        b.setBounds (row);
        r.removeFromTop (3);
    };

    comboRow (modeBox, loopBox);
    {
        r.removeFromTop (15);
        auto row = r.removeFromTop (26);
        noteBox.setBounds (row.removeFromLeft (half - 4));
        row.removeFromLeft (8);
        learnButton.setBounds (row);
        r.removeFromTop (3);
    }
    comboRow (channelBox, chokeBox);

    r.removeFromTop (4);
    auto toggles = r.removeFromTop (24);
    const int w = toggles.getWidth() / 3;
    reverseButton.setBounds (toggles.removeFromLeft (w));
    monoButton.setBounds (toggles.removeFromLeft (w));
    chromaticButton.setBounds (toggles);
}

} // namespace samplex
