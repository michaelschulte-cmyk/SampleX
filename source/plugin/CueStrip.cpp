#include "CueStrip.h"

#include "CuePanel.h"
#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    constexpr core::PlayMode modes[] = { core::PlayMode::gate, core::PlayMode::oneShot, core::PlayMode::loopHold, core::PlayMode::toggle };
    const char* modeNames[] = { "HOLD", "ONE SHOT", "LOOP", "TOGGLE" };
    constexpr core::HeritageModel machines[] = { core::HeritageModel::off, core::HeritageModel::h60, core::HeritageModel::h950,
                                                 core::HeritageModel::h1200, core::HeritageModel::h3000, core::HeritageModel::custom };

    juce::String seconds (double s)
    {
        return s < 1.0 ? juce::String (juce::roundToInt (s * 1000.0)) + " ms" : juce::String (s, 3) + " s";
    }
}

juce::String CueStrip::padName (int note)
{
    if (note >= 36 && note < 100)
    {
        const char bank = static_cast<char> ('A' + (note - 36) / 16);
        return juce::String::charToString (bank) + juce::String ((note - 36) % 16 + 1).paddedLeft ('0', 2);
    }
    return note >= 0 ? CuePanel::noteName (note) : juce::String ("--");
}

CueStrip::CueStrip (SampleXProcessor& p) : processor (p)
{
    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        auto& b = modeButtons[i];
        b.setButtonText (modeNames[i]);
        b.setWantsKeyboardFocus (false);
        b.onClick = [this, i] { apply ([i] (auto& pb) { pb.mode = modes[i]; }); };
        addAndMakeVisible (b);
    }
    modeButtons[0].setTooltip ("Hold: plays while the key or pad is held (default).");
    modeButtons[1].setTooltip ("One Shot: plays to the end, release ignored.");
    modeButtons[2].setTooltip ("Loop: loops while held (Loop toggle under MORE).");
    modeButtons[3].setTooltip ("Toggle: press to start, press again to stop.");

    setupKnob (pitch, "PITCH", -48.0, 48.0, 0.01, 0.0);
    pitch.format = [] (double v) { return (v > 0.0 ? "+" : v < 0.0 ? juce::String::fromUTF8 ("\xe2\x88\x92") : "") + juce::String (std::abs (v), std::abs (v - std::round (v)) < 0.005 ? 0 : 2) + " st"; };
    pitch.slider.setTooltip ("Pitch in semitones. In Tape mode the speed follows (like a turntable); in Elastic and Sync the length stays.");
    pitch.slider.onValueChange = [this] { repaint(); apply ([this] (auto& pb) { pb.pitchSemitones = static_cast<float> (pitch.slider.getValue()); }); };

    setupKnob (speed, "SPEED", 0.25, 4.0, 0.01, 1.0);
    speed.slider.setSkewFactorFromMidPoint (1.0);
    speed.format = [] (double v) { return juce::String (v, v < 1.0 ? 2 : 2) + juce::String::fromUTF8 ("\xc3\x97"); };
    speed.slider.setTooltip ("Playback speed without changing pitch (Elastic). Turning it switches a Tape cue to Elastic. "
                             "0.5x = half speed, 2x = double time.");
    speed.slider.onValueChange = [this]
    {
        repaint();
        apply ([this] (auto& pb)
        {
            if (pb.timeMode == core::TimeMode::sync)
                return;
            pb.timeMode = core::TimeMode::elastic;
            pb.stretch = static_cast<float> (1.0 / speed.slider.getValue());
        });
    };

    setupKnob (gain, "GAIN", -60.0, 12.0, 0.1, 0.0);
    gain.format = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB"; };
    gain.slider.onValueChange = [this] { repaint(); apply ([this] (auto& pb) { pb.gainDb = static_cast<float> (gain.slider.getValue()); }); };

    setupKnob (release, "RELEASE", 1.0, 5000.0, 1.0, 15.0);
    release.slider.setSkewFactorFromMidPoint (200.0);
    release.format = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s"; };
    release.slider.setTooltip ("Fade-out after the key or pad is released.");
    release.slider.onValueChange = [this] { repaint(); apply ([this] (auto& pb) { pb.releaseMs = static_cast<float> (release.slider.getValue()); }); };

    machineBox.addItem ("PURE HD", 1);
    for (size_t i = 1; i < std::size (machines); ++i)
        machineBox.addItem (juce::String (core::heritage::info (machines[i]).name).toUpperCase(), static_cast<int> (i) + 1);
    machineBox.setTooltip ("Sampling machine of this cue (Heritage, inspired by classic samplers, not measured on hardware).");
    machineBox.onChange = [this]
    {
        const auto id = machineBox.getSelectedId();
        if (id <= 0)
            return;
        const auto model = machines[static_cast<size_t> (id - 1)];
        apply ([model] (auto& pb)
        {
            if (model == core::HeritageModel::custom)
            {
                if (! pb.heritage.isActive())
                    pb.heritage = core::heritage::preset (core::HeritageModel::custom);
                pb.heritage.model = core::HeritageModel::custom;
                return;
            }
            const float rec = pb.heritage.recordSemitones;
            pb.heritage = core::heritage::preset (model);
            pb.heritage.recordSemitones = model == core::HeritageModel::off ? 0.0f : rec;
            if (model == core::HeritageModel::off)
                pb.pitchSemitones += rec;
        });
    };

    timeBox.addItemList ({ "TAPE", "ELASTIC", "SYNC" }, 1);
    timeBox.setTooltip ("Tape: pitch changes speed. Elastic: speed and pitch separate. Sync: the cue lasts a number of beats at the host tempo.");
    timeBox.onChange = [this] { apply ([this] (auto& pb) { pb.timeMode = static_cast<core::TimeMode> (timeBox.getSelectedId() - 1); }); };

    reverseButton.setClickingTogglesState (true);
    reverseButton.setTooltip ("Play the cue backwards.");
    reverseButton.onClick = [this] { apply ([this] (auto& pb) { pb.reverse = reverseButton.getToggleState(); }); };
    lockButton.setTooltip ("Locked cues cannot be moved, deleted or replaced by a flip (L).");
    lockButton.onClick = [this] { processor.toggleCueLock (shownCue); };
    deleteButton.setTooltip ("Delete the cue (Delete key). Undo brings it back.");
    deleteButton.onClick = [this] { processor.deleteCue (shownCue); };
    moreButton.setClickingTogglesState (false);
    moreButton.setTooltip ("All cue settings: envelope, pan, start and end, loop, note and channel, choke group, Heritage details.");
    moreButton.onClick = [this] { if (onMore) onMore(); };

    for (auto* c : { static_cast<juce::Component*> (&machineBox), static_cast<juce::Component*> (&timeBox),
                     static_cast<juce::Component*> (&reverseButton), static_cast<juce::Component*> (&lockButton),
                     static_cast<juce::Component*> (&deleteButton), static_cast<juce::Component*> (&moreButton) })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (*c);
    }
}

void CueStrip::setupKnob (Knob& k, const juce::String& name, double min, double max, double step, double def)
{
    k.name = name;
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, def);
    k.slider.setWantsKeyboardFocus (false);
    k.slider.setPopupDisplayEnabled (true, true, nullptr);
    k.slider.onDragStart = [this] { processor.beginCueEditGesture(); };
    k.slider.onDragEnd = [this] { processor.endCueEditGesture(); };
    addAndMakeVisible (k.slider);
}

void CueStrip::setMoreOpen (bool open)
{
    moreButton.setToggleState (open, juce::dontSendNotification);
    moreButton.setButtonText (open ? juce::String::fromUTF8 ("MORE \xe2\x96\xb4") : juce::String::fromUTF8 ("MORE \xe2\x96\xbe"));
}

void CueStrip::apply (const std::function<void (core::CuePlayback&)>& change)
{
    if (updating)
        return;
    const auto* cue = processor.getCues().find (shownCue);
    if (cue == nullptr)
        return;
    // Batch edit: with several pads selected (Shift-click), the change goes to every cue on them.
    const auto ids = batchCues();
    if (ids.size() > 1)
    {
        processor.applyToCues (ids, change);
        return;
    }
    auto pb = cue->playback;
    change (pb);
    pb.sanitise();
    processor.setCuePlayback (shownCue, pb);
}

std::vector<core::CueId> CueStrip::batchCues() const
{
    std::vector<core::CueId> ids;
    if (! getSelectedNotes)
        return ids;
    const auto notes = getSelectedNotes();
    if (notes.empty())
        return ids;
    ids.push_back (shownCue);
    for (const auto& c : processor.getCues().cues())
        if (c.id != shownCue && std::find (notes.begin(), notes.end(), c.playback.midiNote) != notes.end())
            ids.push_back (c.id);
    return ids;
}

double CueStrip::sourceRate() const
{
    const auto* cue = processor.getCues().find (shownCue);
    if (cue == nullptr)
        return 0.0;
    for (const auto& slot : processor.getSources().slots())
        if (slot->ref.id == cue->source && slot->asset != nullptr)
            return slot->asset->sampleRate();
    return 0.0;
}

void CueStrip::refresh()
{
    shownCue = processor.getSelectedCue();
    const auto* cue = processor.getCues().find (shownCue);
    const bool has = cue != nullptr, locked = has && cue->locked;
    const juce::ScopedValueSetter<bool> guard (updating, true);

    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        const bool on = has && (cue->playback.mode == modes[i] || (i == 2 && cue->playback.mode == core::PlayMode::loopToggle));
        modeButtons[i].setToggleState (on, juce::dontSendNotification);
        modeButtons[i].setEnabled (has && ! locked);
    }

    for (auto* k : { &pitch, &speed, &gain, &release })
        k->slider.setEnabled (has && ! locked);
    for (auto* c : { &machineBox, &timeBox })
        c->setEnabled (has && ! locked);
    reverseButton.setEnabled (has && ! locked);
    lockButton.setEnabled (has);
    deleteButton.setEnabled (has && ! locked);
    moreButton.setEnabled (true);

    if (has)
    {
        const auto& pb = cue->playback;
        const auto set = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown()) s.setValue (v, juce::dontSendNotification); };
        set (pitch.slider, pb.pitchSemitones);
        const double spd = pb.timeMode == core::TimeMode::tape ? std::pow (2.0, (pb.pitchSemitones + pb.fineCents / 100.0) / 12.0)
                                                                : 1.0 / std::max (0.25f, pb.stretch);
        set (speed.slider, juce::jlimit (0.25, 4.0, spd));
        speed.slider.setEnabled (! locked && pb.timeMode != core::TimeMode::sync);
        set (gain.slider, pb.gainDb);
        set (release.slider, pb.releaseMs);
        for (size_t i = 0; i < std::size (machines); ++i)
            if (machines[i] == pb.heritage.model)
                machineBox.setSelectedId (static_cast<int> (i) + 1, juce::dontSendNotification);
        timeBox.setSelectedId (static_cast<int> (pb.timeMode) + 1, juce::dontSendNotification);
        reverseButton.setToggleState (pb.reverse, juce::dontSendNotification);
        lockButton.setButtonText (locked ? "UNLOCK" : "LOCK");
    }
    repaint();
}

void CueStrip::paint (juce::Graphics& g)
{
    const auto* cue = processor.getCues().find (shownCue);
    auto t = titleArea;
    g.setColour (theme::textGraphite);
    g.setFont (theme::heading (22.0f));
    g.drawText (cue != nullptr ? "CUE " + padName (cue->playback.midiNote) : juce::String ("NO CUE SELECTED"), t, juce::Justification::centredLeft);

    if (cue != nullptr)
    {
        g.setColour (theme::textMuted);
        g.setFont (theme::label (13.0f, false));
        juce::String midi = cue->playback.midiNote >= 0 ? "MIDI " + juce::String (cue->playback.midiNote) + " (" + CuePanel::noteName (cue->playback.midiNote) + ")"
                                                         : juce::String ("NO NOTE");
        midi << (cue->playback.midiChannel > 0 ? juce::String::fromUTF8 (" \xc2\xb7 CH ") + juce::String (cue->playback.midiChannel) : juce::String());
        if (cue->locked)
            midi << juce::String::fromUTF8 (" \xc2\xb7 LOCKED");
        if (const auto n = batchCues().size(); n > 1)
            midi << juce::String::fromUTF8 (" \xc2\xb7 BATCH: ") + juce::String ((int) n) + " CUES";
        g.drawText (midi, t.withTrimmedLeft (160).withTrimmedRight (230), juce::Justification::centredLeft, true);
    }

    for (const auto* k : { &pitch, &speed, &gain, &release })
    {
        auto a = k->textArea;
        g.setColour (theme::textMuted);
        g.setFont (theme::label (13.0f));
        g.drawText (k->name, a.removeFromTop (16), juce::Justification::centred);
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (16.0f));
        g.drawText (cue != nullptr ? k->format (k->slider.getValue()) : juce::String ("-"), a.removeFromTop (18), juce::Justification::centred);
    }

    // Region length, playback length, speed ratio and pitch: four separate facts.
    if (cue != nullptr)
    {
        const double rate = sourceRate();
        if (rate > 0.0)
        {
            const auto& pb = cue->playback;
            const double region = static_cast<double> (cue->range.length()) / rate;
            const double cents = pb.pitchSemitones * 100.0 + pb.fineCents + processor.globalPitch->get() * 100.0 + processor.globalFine->get();
            double ratio = 1.0, playback = region;
            juce::String how;
            if (pb.timeMode == core::TimeMode::tape)
            {
                ratio = std::pow (2.0, cents / 1200.0);
                playback = region / ratio;
                how = "Tape: pitch and speed together";
            }
            else if (pb.timeMode == core::TimeMode::elastic)
            {
                ratio = 1.0 / pb.stretch;
                playback = region * pb.stretch;
                how = "Elastic: speed and pitch separate";
            }
            else
            {
                const double bpm = processor.getHostTempo() > 0.0 ? processor.getHostTempo() : 120.0;
                playback = pb.syncBeats * 60.0 / bpm;
                ratio = playback > 0.0 ? region / playback : 1.0;
                how = "Sync: " + juce::String (pb.syncBeats, 2) + " beats at " + juce::String (bpm, 1) + " BPM";
            }
            const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
            const auto arrow = juce::String::fromUTF8 (" \xe2\x86\x92 ");
            g.setColour (theme::textMuted);
            g.setFont (theme::label (12.5f, false));
            g.drawText ("Region " + seconds (region) + arrow + "plays " + seconds (playback) + dot + "speed " + juce::String (ratio, 2)
                            + juce::String::fromUTF8 ("\xc3\x97") + dot + "pitch " + juce::String (cents / 100.0, 2) + " st" + dot + how,
                        infoArea, juce::Justification::centredLeft, true);
        }
    }
}

void CueStrip::resized()
{
    auto r = getLocalBounds().reduced (14, 8);
    auto top = r.removeFromTop (28);
    titleArea = top;
    auto buttons = top.removeFromRight (220);
    deleteButton.setBounds (buttons.removeFromRight (100).reduced (0, 2));
    buttons.removeFromRight (8);
    lockButton.setBounds (buttons.removeFromRight (100).reduced (0, 2));
    r.removeFromTop (8);

    auto modeRow = r.removeFromTop (32);
    const int mw = (modeRow.getWidth() - 3 * 10) / 4;
    for (auto& b : modeButtons)
    {
        b.setBounds (modeRow.removeFromLeft (mw));
        modeRow.removeFromLeft (10);
    }
    r.removeFromTop (6);

    auto bottom = r.removeFromBottom (32);
    infoArea = r.removeFromBottom (18);
    r.removeFromBottom (4);

    const int kw = r.getWidth() / 4;
    for (auto* k : { &pitch, &speed, &gain, &release })
    {
        auto cell = r.removeFromLeft (kw);
        k->textArea = cell.removeFromBottom (36);
        k->slider.setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getHeight(), 64), juce::jmin (cell.getHeight(), 64)));
    }

    machineBox.setBounds (bottom.removeFromLeft (230));
    bottom.removeFromLeft (10);
    reverseButton.setBounds (bottom.removeFromLeft (100));
    bottom.removeFromLeft (10);
    timeBox.setBounds (bottom.removeFromLeft (110));
    bottom.removeFromLeft (10);
    moreButton.setBounds (bottom.removeFromRight (110));
}

} // namespace samplex
