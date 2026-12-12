#include "CuePanel.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

CuePanel::CuePanel (SampleXProcessor& p) : processor (p)
{
    setupCombo (modeBox, modeLabel, "Mode");
    modeBox.addItemList ({ "Gate", "One-Shot", "Toggle", "Loop (hold)", "Loop (toggle)" }, 1);
    modeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.mode = static_cast<core::PlayMode> (modeBox.getSelectedId() - 1); }); };

    setupCombo (loopBox, loopLabel, "Loop");
    loopBox.addItemList ({ "Forward", "Ping-Pong" }, 1);
    loopBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.loopDirection = static_cast<core::LoopDirection> (loopBox.getSelectedId() - 1); }); };

    setupCombo (chokeBox, chokeLabel, "Choke");
    chokeBox.addItem ("Off", 1);
    for (int g = 1; g <= 16; ++g)
        chokeBox.addItem (juce::String (g), g + 1);
    chokeBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.chokeGroup = chokeBox.getSelectedId() - 1; }); };

    setupCombo (noteBox, noteLabel, "Note");
    noteBox.addItem ("None", 1);
    for (int n = 0; n < 128; ++n)
        noteBox.addItem (noteName (n), n + 2);
    noteBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiNote = noteBox.getSelectedId() - 2; }); };

    setupCombo (channelBox, channelLabel, "Channel");
    channelBox.addItem ("Any", 1);
    for (int c = 1; c <= 16; ++c)
        channelBox.addItem (juce::String (c), c + 1);
    channelBox.onChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.midiChannel = channelBox.getSelectedId() - 1; }); };

    for (auto* b : { &reverseButton, &monoButton, &chromaticButton })
    {
        b->setColour (juce::ToggleButton::textColourId, theme::textGraphite);
        b->setColour (juce::ToggleButton::tickColourId, theme::brandCopper);
        b->setColour (juce::ToggleButton::tickDisabledColourId, theme::textGraphite.withAlpha (0.5f));
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }

    chromaticButton.setTooltip ("Play this cue chromatically in the Chromatic and Hybrid key modes; its note is the root key.");
    chromaticButton.onClick = [this]
    {
        if (! updating)
            processor.setChromaticCue (chromaticButton.getToggleState() ? shownCue : core::CueId {});
    };

    learnButton.setTooltip ("Press, then play a MIDI key or pad: that key plays this cue.");
    learnButton.setWantsKeyboardFocus (false);
    learnButton.setColour (juce::TextButton::buttonColourId, theme::panelGraphite);
    learnButton.setColour (juce::TextButton::buttonOnColourId, theme::brandCopper);
    learnButton.setColour (juce::TextButton::textColourOffId, theme::textOnDark);
    learnButton.setColour (juce::TextButton::textColourOnId, theme::textOnDark);
    learnButton.onClick = [this]
    {
        processor.armLearn (processor.getLearnTarget() == shownCue ? core::CueId {} : shownCue);
    };
    addAndMakeVisible (learnButton);

    reverseButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.reverse = reverseButton.getToggleState(); }); };
    monoButton.onClick = [this] { apply ([this] (core::CuePlayback& pb) { pb.mono = monoButton.getToggleState(); }); };

    setupKnob (pitch, "Pitch", -48.0, 48.0, 1.0, 0.0, " st");
    setupKnob (fine, "Fine", -100.0, 100.0, 1.0, 0.0, " ct");
    setupKnob (gain, "Gain", -60.0, 12.0, 0.1, 0.0, " dB");
    setupKnob (pan, "Pan", -1.0, 1.0, 0.01, 0.0, {});
    setupKnob (attack, "Attack", 0.5, 2000.0, 0.1, 1.0, " ms");
    setupKnob (release, "Release", 1.0, 5000.0, 0.1, 15.0, " ms");
    setupKnob (xfade, "Loop X-Fade", 0.0, 500.0, 0.1, 5.0, " ms");
    setupKnob (velocity, "Velocity", 0.0, 100.0, 1.0, 100.0, " %");

    for (auto* k : { &attack, &release, &xfade })
        k->slider.setSkewFactorFromMidPoint (k == &xfade ? 20.0 : 50.0);

    pitch.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.pitchSemitones = static_cast<float> (pitch.slider.getValue()); }); };
    fine.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.fineCents = static_cast<float> (fine.slider.getValue()); }); };
    gain.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.gainDb = static_cast<float> (gain.slider.getValue()); }); };
    pan.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.pan = static_cast<float> (pan.slider.getValue()); }); };
    attack.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.attackMs = static_cast<float> (attack.slider.getValue()); }); };
    release.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.releaseMs = static_cast<float> (release.slider.getValue()); }); };
    xfade.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.loopCrossfadeMs = static_cast<float> (xfade.slider.getValue()); }); };
    velocity.slider.onValueChange = [this] { apply ([this] (core::CuePlayback& pb) { pb.velocitySensitivity = static_cast<float> (velocity.slider.getValue() / 100.0); }); };

    emptyHint.setText ("Select a cue to edit how it plays.", juce::dontSendNotification);
    emptyHint.setColour (juce::Label::textColourId, theme::textGraphite.withAlpha (0.7f));
    emptyHint.setJustificationType (juce::Justification::centred);
    addChildComponent (emptyHint);

    refresh();
}

juce::String CuePanel::noteName (int note)
{
    // C3 = 60 convention (as in many DAWs; hosts differ, see docs/MIDI_MAPPING.md).
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 2) + " (" + juce::String (note) + ")";
}

void CuePanel::setupKnob (Knob& k, const juce::String& name, double min, double max, double step, double def, const juce::String& suffix)
{
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, def);
    k.slider.setTextValueSuffix (suffix);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 18);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, theme::brandCopper);
    k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, theme::panelGraphite.withAlpha (0.35f));
    k.slider.setColour (juce::Slider::thumbColourId, theme::panelGraphite);
    k.slider.setColour (juce::Slider::textBoxTextColourId, theme::textGraphite);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setWantsKeyboardFocus (false);
    k.slider.onDragStart = [this] { processor.beginCueEditGesture(); };
    k.slider.onDragEnd = [this] { processor.endCueEditGesture(); };
    addAndMakeVisible (k.slider);

    k.label.setText (name, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setColour (juce::Label::textColourId, theme::textGraphite);
    k.label.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (k.label);
}

void CuePanel::setupCombo (juce::ComboBox& box, juce::Label& label, const juce::String& name)
{
    box.setColour (juce::ComboBox::backgroundColourId, theme::panelGraphite);
    box.setColour (juce::ComboBox::textColourId, theme::textOnDark);
    box.setColour (juce::ComboBox::arrowColourId, theme::textOnDark);
    box.setWantsKeyboardFocus (false);
    addAndMakeVisible (box);

    label.setText (name, juce::dontSendNotification);
    label.setColour (juce::Label::textColourId, theme::textGraphite);
    label.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (label);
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

void CuePanel::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    shownCue = processor.getSelectedCue();
    const auto* cue = processor.getCues().find (shownCue);
    const bool enabled = cue != nullptr && ! cue->locked;

    emptyHint.setVisible (cue == nullptr);

    for (auto* c : getChildren())
        if (c != &emptyHint)
        {
            c->setVisible (cue != nullptr);
            c->setEnabled (enabled);
        }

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
    learnButton.setButtonText (learning ? "Press a key..." : "Learn");
    pitch.slider.setValue (pb.pitchSemitones, juce::dontSendNotification);
    fine.slider.setValue (pb.fineCents, juce::dontSendNotification);
    gain.slider.setValue (pb.gainDb, juce::dontSendNotification);
    pan.slider.setValue (pb.pan, juce::dontSendNotification);
    attack.slider.setValue (pb.attackMs, juce::dontSendNotification);
    release.slider.setValue (pb.releaseMs, juce::dontSendNotification);
    xfade.slider.setValue (pb.loopCrossfadeMs, juce::dontSendNotification);
    velocity.slider.setValue (pb.velocitySensitivity * 100.0, juce::dontSendNotification);

    const bool looping = pb.mode == core::PlayMode::loopHold || pb.mode == core::PlayMode::loopToggle;
    loopBox.setEnabled (enabled && looping);
    xfade.slider.setEnabled (enabled && looping);
}

void CuePanel::paint (juce::Graphics& g)
{
    g.setColour (theme::chassisShade);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    if (const auto* cue = processor.getCues().find (shownCue))
    {
        auto title = getLocalBounds().reduced (12, 8).removeFromTop (18);
        g.setColour (juce::Colour (cue->colourArgb));
        g.fillRoundedRectangle (title.removeFromLeft (10).withSizeKeepingCentre (10, 10).toFloat(), 2.0f);
        title.removeFromLeft (8);
        g.setColour (theme::textGraphite);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("CUE " + juce::String (cue->id.value) + (cue->locked ? "   (locked)" : ""), title, juce::Justification::centredLeft);
    }
}

void CuePanel::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    emptyHint.setBounds (area);
    area.removeFromTop (22);

    // Left: choices. Right: knobs.
    auto left = area.removeFromLeft (juce::jmin (480, area.getWidth() / 2));
    const int rowH = 26;

    auto row = [&left, rowH] { auto r = left.removeFromTop (rowH); left.removeFromTop (4); return r; };
    auto pair = [] (juce::Rectangle<int> r, juce::Label& l, juce::ComboBox& b)
    {
        l.setBounds (r.removeFromLeft (60));
        b.setBounds (r);
    };

    {
        auto r = row();
        pair (r.removeFromLeft (r.getWidth() / 2 - 4), modeLabel, modeBox);
        r.removeFromLeft (8);
        pair (r, loopLabel, loopBox);
    }
    {
        auto r = row();
        auto noteArea = r.removeFromLeft (r.getWidth() / 2 - 4);
        learnButton.setBounds (noteArea.removeFromRight (86));
        noteArea.removeFromRight (4);
        pair (noteArea, noteLabel, noteBox);
        r.removeFromLeft (8);
        pair (r, channelLabel, channelBox);
    }
    {
        auto r = row();
        pair (r.removeFromLeft (r.getWidth() / 2 - 4), chokeLabel, chokeBox);
        r.removeFromLeft (8);
        const int w3 = r.getWidth() / 3;
        reverseButton.setBounds (r.removeFromLeft (w3));
        monoButton.setBounds (r.removeFromLeft (w3));
        chromaticButton.setBounds (r);
    }

    area.removeFromLeft (16);
    Knob* knobs[] = { &pitch, &fine, &gain, &pan, &attack, &release, &xfade, &velocity };
    const int w = area.getWidth() / 8;

    for (auto* k : knobs)
    {
        auto col = area.removeFromLeft (w);
        k->label.setBounds (col.removeFromTop (16));
        k->slider.setBounds (col.reduced (2, 0));
    }
}

} // namespace samplex
