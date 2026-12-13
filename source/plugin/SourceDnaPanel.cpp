#include "SourceDnaPanel.h"

#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    constexpr core::MediaType mediaTypes[] = { core::MediaType::clean, core::MediaType::vinyl, core::MediaType::reel, core::MediaType::cassette };
    constexpr core::HeritageModel machines[] = { core::HeritageModel::off, core::HeritageModel::h60, core::HeritageModel::h950,
                                                 core::HeritageModel::h1200, core::HeritageModel::h3000 };

    juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; }
}

void SourceDnaPanel::MediumButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();
    g.setColour (on ? theme::brandCopper : theme::panelGraphite.brighter (highlighted ? 0.12f : 0.05f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? theme::ledAmber.withAlpha (0.7f) : theme::panelLine);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    if (down)
        r.translate (0.0f, 1.0f);

    // Own line icons (no third-party assets).
    const auto ink = on ? theme::panelWell : theme::textOnDark;
    auto icon = r.removeFromTop (r.getHeight() * 0.58f).withSizeKeepingCentre (26.0f, 20.0f);
    g.setColour (ink);
    const auto c = icon.getCentre();
    switch (type)
    {
        case core::MediaType::clean:
        {
            const float hs[] = { 0.3f, 0.7f, 1.0f, 0.55f, 0.85f, 0.4f };
            for (int i = 0; i < 6; ++i)
            {
                const float h = icon.getHeight() * hs[i];
                g.fillRoundedRectangle (icon.getX() + 2.0f + static_cast<float> (i) * 4.0f, c.y - h / 2.0f, 2.0f, h, 1.0f);
            }
            break;
        }
        case core::MediaType::vinyl:
            g.drawEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (c), 1.6f);
            g.drawEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (c), 1.0f);
            g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (c));
            break;
        case core::MediaType::reel:
            g.drawEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (c), 1.6f);
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (c));
            break;
        case core::MediaType::cassette:
        {
            const auto body = juce::Rectangle<float> (24.0f, 16.0f).withCentre (c);
            g.drawRoundedRectangle (body, 2.5f, 1.6f);
            g.drawEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c.translated (-5.0f, -1.5f)), 1.2f);
            g.drawEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c.translated (5.0f, -1.5f)), 1.2f);
            g.drawLine (body.getX() + 6.0f, body.getBottom() - 1.0f, body.getX() + 8.0f, body.getBottom() - 4.0f, 1.2f);
            g.drawLine (body.getRight() - 6.0f, body.getBottom() - 1.0f, body.getRight() - 8.0f, body.getBottom() - 4.0f, 1.2f);
            g.drawLine (body.getX() + 8.0f, body.getBottom() - 4.0f, body.getRight() - 8.0f, body.getBottom() - 4.0f, 1.2f);
            break;
        }
    }

    g.setFont (theme::label (15.0f));
    g.drawText (getButtonText(), r, juce::Justification::centredTop);
}

SourceDnaPanel::SourceDnaPanel (SampleXProcessor& p) : processor (p)
{
    for (size_t i = 0; i < media.size(); ++i)
    {
        const auto info = core::media::info (mediaTypes[i]);
        media[i] = std::make_unique<MediumButton> (mediaTypes[i], info.name);
        media[i]->setTooltip (juce::String (info.title) + ": " + info.summary + ". Rendered from the original, which stays untouched.");
        media[i]->setWantsKeyboardFocus (false);
        media[i]->onClick = [this, i] { chooseMedium (mediaTypes[i]); };
        addAndMakeVisible (*media[i]);
    }

    setupRow (character, "Character", 0.0, 1.0, 0.01, 0.6, percent, [] (auto& d, double v) { d.character = static_cast<float> (v); });
    character.slider.setTooltip ("How strongly the medium colours the sound: frequency response, head bump or cartridge, saturation curve.");
    setupRow (noise, "Noise", 0.0, 1.0, 0.01, 0.25, percent, [] (auto& d, double v) { d.noise = static_cast<float> (v); });
    noise.slider.setTooltip ("Hiss on tape; surface noise and rumble on vinyl. 0 = none at all.");
    setupRow (drive, "Input Drive", -6.0, 18.0, 0.1, 0.0,
              [] (double v) { return (v >= 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; },
              [] (auto& d, double v) { d.driveDb = static_cast<float> (v); });
    drive.slider.setTooltip ("Level into the medium. Higher saturates more (tape compresses the highs first). The result is level matched.");
    setupRow (wow, "Wow & flutter", 0.0, 1.0, 0.01, 0.5, percent, [] (auto& d, double v) { d.wow = static_cast<float> (v); });
    wow.slider.setTooltip ("Speed instability, scaled to the medium: barely on reel, clearly on cassette, the slow once-per-turn wow on vinyl.");
    setupRow (wear, "Wear", 0.0, 1.0, 0.01, 0.2, percent, [] (auto& d, double v) { d.wear = static_cast<float> (v); });
    wear.slider.setTooltip ("Condition. Vinyl: crackle and pops (pops repeat once per turn). Tape: dropouts, head wear, azimuth error.");

    speedBox.addItemList ({ "7.5 ips", "15 ips", "30 ips" }, 1);
    speedBox.setTooltip ("Reel tape speed: slower = earlier high-frequency loss, lower head bump, more hiss.");
    speedBox.onChange = [this] { apply ([this] (auto& d) { d.tapeSpeed = speedBox.getSelectedId() - 1; }); };

    machineBox.addItem ("Pure HD (no machine)", 1);
    for (size_t i = 1; i < std::size (machines); ++i)
        machineBox.addItem (core::heritage::info (machines[i]).name, static_cast<int> (i) + 1);
    machineBox.setSelectedId (1, juce::dontSendNotification);
    machineBox.setTooltip ("Sampling machine for all unlocked cues of this sample (Heritage, inspired by classic samplers). "
                           "Each cue can still have its own in the cue controls.");

    applyMachineButton.setTooltip ("Gives every unlocked cue of this sample the chosen machine (one undo step).");
    applyMachineButton.onClick = [this]
    {
        const auto id = machineBox.getSelectedId();
        if (id > 0)
            processor.setHeritageForAll (machines[static_cast<size_t> (id - 1)]);
    };

    matchButton.setTooltip ("Keeps the loudness of the original, so switching media compares colour, not level.");
    matchButton.onClick = [this] { apply ([this] (auto& d) { d.levelMatch = matchButton.getToggleState(); }); };
    advancedButton.setTooltip ("Show wow and flutter, wear, tape speed and level match.");
    advancedButton.onClick = [this] { resized(); repaint(); };
    chainButton.setTooltip ("Show the order of the signal chain.");
    chainButton.onClick = [this] { showChain = chainButton.getToggleState(); repaint(); };

    for (auto* c : { static_cast<juce::Component*> (&speedBox), static_cast<juce::Component*> (&machineBox),
                     static_cast<juce::Component*> (&matchButton), static_cast<juce::Component*> (&advancedButton),
                     static_cast<juce::Component*> (&chainButton), static_cast<juce::Component*> (&applyMachineButton),
                     static_cast<juce::Component*> (&closeButton) })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (*c);
    }

    for (auto* b : { &applyMachineButton, &closeButton })
        SampleXLookAndFeel::setDarkKey (*b);
    for (auto* t : { &matchButton, &advancedButton, &chainButton })
        t->setColour (juce::ToggleButton::textColourId, theme::textOnDark);

    closeButton.onClick = [this] { close(); };
}

void SourceDnaPanel::setupRow (Row& row, const juce::String& name, double min, double max, double step, double def,
                               std::function<juce::String (double)> format, std::function<void (core::MediaDna&, double)> write)
{
    row.name = name;
    row.format = std::move (format);
    row.slider.setRange (min, max, step);
    row.slider.setDoubleClickReturnValue (true, def);
    row.slider.setWantsKeyboardFocus (false);
    row.slider.setColour (juce::Slider::trackColourId, theme::ledAmber);
    // A render per change is wasteful during a drag: render once when the drag ends.
    auto push = [this, &row, write]
    {
        const auto v = row.slider.getValue();
        apply ([&] (core::MediaDna& d) { write (d, v); });
    };
    row.slider.onValueChange = [this, &row, push]
    {
        repaint (row.labelArea);
        if (! row.slider.isMouseButtonDown())
            push();
    };
    row.slider.onDragEnd = push;
    addAndMakeVisible (row.slider);
}

void SourceDnaPanel::apply (const std::function<void (core::MediaDna&)>& change)
{
    if (updating)
        return;
    auto d = processor.getMediaDna();
    change (d);
    processor.setMediaDna (d);
    repaint();
}

void SourceDnaPanel::chooseMedium (core::MediaType type)
{
    apply ([type] (auto& d) { d.type = type; });
    refresh();
}

void SourceDnaPanel::open()
{
    opened = true;
    setVisible (true);
    refresh();
}

void SourceDnaPanel::close()
{
    if (! opened)
        return;
    opened = false;
    setVisible (false);
    if (onClosed)
        onClosed();
}

void SourceDnaPanel::refresh()
{
    const auto& d = processor.getMediaDna();
    const juce::ScopedValueSetter<bool> guard (updating, true);

    for (size_t i = 0; i < media.size(); ++i)
        media[i]->setToggleState (d.type == mediaTypes[i], juce::dontSendNotification);

    const auto set = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown()) s.setValue (v, juce::dontSendNotification); };
    set (character.slider, d.character);
    set (noise.slider, d.noise);
    set (drive.slider, d.driveDb);
    set (wow.slider, d.wow);
    set (wear.slider, d.wear);
    speedBox.setSelectedId (d.tapeSpeed + 1, juce::dontSendNotification);
    matchButton.setToggleState (d.levelMatch, juce::dontSendNotification);

    const bool active = d.isActive();
    for (auto* r : { &character, &noise, &drive, &wow, &wear })
        r->slider.setEnabled (active);
    speedBox.setEnabled (d.type == core::MediaType::reel);
    matchButton.setEnabled (active);

    // The machine box shows the machine all cues of this sample share, if they do.
    std::optional<core::HeritageModel> shared;
    bool mixed = false;
    for (const auto& c : processor.getCues().cues())
        if (c.source == processor.getActiveSourceId())
        {
            if (shared && *shared != c.playback.heritage.model)
                mixed = true;
            shared = c.playback.heritage.model;
        }
    if (shared && ! mixed)
        for (size_t i = 0; i < std::size (machines); ++i)
            if (machines[i] == *shared)
                machineBox.setSelectedId (static_cast<int> (i) + 1, juce::dontSendNotification);
    repaint();
}

void SourceDnaPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    const auto& d = processor.getMediaDna();
    const auto info = core::media::info (d.type);
    auto t = titleArea;
    g.setColour (theme::ledAmber);
    g.setFont (theme::heading (20.0f));
    g.drawText ("SOURCE DNA", t.removeFromTop (22), juce::Justification::centredLeft);
    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.0f, false));
    g.drawText ("VIRTUAL RECORDING MEDIA", t.removeFromTop (16), juce::Justification::centredLeft);
    t.removeFromTop (4);
    g.setColour (theme::textOnDark);
    g.setFont (theme::label (15.0f));
    g.drawText (info.title, t.removeFromTop (18), juce::Justification::centredLeft);
    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.0f, false));
    juce::String text = info.summary;
    if (d.isActive() && processor.isMediaRendering())
        text << ". Rendering... (the original plays until ready)";
    else if (d.isActive() && processor.getMediaCompare())
        text << ". A/B: the original is playing.";
    g.drawFittedText (text, t, juce::Justification::topLeft, 3);

    for (const auto* r : { &character, &noise, &drive, &wow, &wear })
    {
        if (! r->slider.isVisible())
            continue;
        auto l = r->labelArea;
        g.setColour (theme::textOnDark);
        g.setFont (theme::label (13.5f));
        g.drawText (r->name, l, juce::Justification::centredLeft);
        g.setColour (theme::ledAmber);
        g.setFont (theme::value (12.0f));
        g.drawText (r->format (r->slider.getValue()), l, juce::Justification::centredRight);
    }

    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.0f));
    g.drawText ("SAMPLING MACHINE", machineLabel, juce::Justification::centredLeft);

    if (showChain)
    {
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (12.0f, false));
        g.drawFittedText (juce::String::fromUTF8 ("Original \xe2\x86\x92 Source DNA (") + info.name
                              + juce::String::fromUTF8 (") \xe2\x86\x92 Heritage (per cue) \xe2\x86\x92 Cue: pitch, speed, envelope \xe2\x86\x92 Output FX"),
                          chainArea, juce::Justification::topLeft, 2);
    }
}

void SourceDnaPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    titleArea = r.removeFromLeft (230);
    r.removeFromLeft (12);

    auto buttons = r.removeFromLeft (300);
    auto mediaRow = buttons.removeFromTop (64);
    const int bw = mediaRow.getWidth() / 4;
    for (auto& m : media)
        m->setBounds (mediaRow.removeFromLeft (bw).reduced (3, 0));
    buttons.removeFromTop (8);
    auto toggles = buttons.removeFromTop (22);
    advancedButton.setBounds (toggles.removeFromLeft (100));
    chainButton.setBounds (toggles.removeFromLeft (110));
    chainArea = buttons.withTrimmedTop (4);
    r.removeFromLeft (16);

    auto right = r.removeFromRight (220);
    machineLabel = right.removeFromTop (16);
    machineBox.setBounds (right.removeFromTop (28));
    right.removeFromTop (6);
    applyMachineButton.setBounds (right.removeFromTop (26));
    right.removeFromTop (6);
    closeButton.setBounds (right.removeFromTop (26).removeFromRight (90));
    r.removeFromRight (16);

    const bool advanced = advancedButton.getToggleState();
    auto main = r;
    auto extra = advanced ? main.removeFromRight (main.getWidth() / 2 - 8) : juce::Rectangle<int>();
    if (advanced)
        main.removeFromRight (16);

    auto layoutRow = [] (Row& row, juce::Rectangle<int>& area)
    {
        row.labelArea = area.removeFromTop (18);
        row.slider.setBounds (area.removeFromTop (22));
        area.removeFromTop (6);
    };
    for (auto* row : { &character, &noise, &drive })
        layoutRow (*row, main);

    for (auto* row : { &wow, &wear })
    {
        row->slider.setVisible (advanced);
        if (advanced)
            layoutRow (*row, extra);
    }
    speedBox.setVisible (advanced);
    matchButton.setVisible (advanced);
    if (advanced)
    {
        auto last = extra.removeFromTop (26);
        speedBox.setBounds (last.removeFromLeft (100));
        last.removeFromLeft (10);
        matchButton.setBounds (last);
    }
}

} // namespace samplex
