#include "FlipPanel.h"

#include "Theme.h"

namespace samplex
{

namespace
{
    juce::Colour conceptColour (int i)
    {
        static const juce::uint32 c[] = { 0xffd9822b, 0xff7fa37a, 0xff4f9aa0, 0xffb5553c };
        return juce::Colour (c[i % 4]);
    }
}

void FlipPanel::MidiButton::mouseDrag (const juce::MouseEvent& e)
{
    juce::TextButton::mouseDrag (e);
    if (dragged || e.getDistanceFromDragStart() < 8 || ! makeFile)
        return;
    dragged = true;
    const auto file = makeFile();
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

FlipPanel::FlipPanel (SampleXProcessor& p) : processor (p)
{
    seed = static_cast<std::uint32_t> (juce::Random::getSystemRandom().nextInt()) | 1u;

    auto styleDark = [] (juce::Button& b)
    {
        b.setWantsKeyboardFocus (false);
        b.setColour (juce::TextButton::buttonColourId, theme::panelGraphite);
        b.setColour (juce::TextButton::buttonOnColourId, theme::ledAmber);
        b.setColour (juce::TextButton::textColourOffId, theme::textOnDark);
        b.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1d1b18));
    };

    for (int v = 0; v < core::numFlipVibes; ++v)
    {
        auto& b = vibeButtons[static_cast<size_t> (v)];
        const auto info = core::flipVibeInfo (static_cast<core::FlipVibe> (v));
        b.setButtonText (juce::String (info.name).toUpperCase());
        b.setTooltip (juce::String (info.summary) + ". Suggested input: " + core::media::info (info.media).name
                      + ". Rule-based recipe, not genre detection.");
        b.setClickingTogglesState (false);
        b.onClick = [this, v] { setVibe (static_cast<core::FlipVibe> (v)); };
        styleDark (b);
        addAndMakeVisible (b);
    }
    vibeButtons[0].setToggleState (true, juce::dontSendNotification);

    generateButton.setTooltip ("Analyses the whole sample and makes four different concepts (techniques of the vibe). "
                               "Nothing changes on the pads until you APPLY. Locked concepts stay.");
    generateButton.setWantsKeyboardFocus (false);
    generateButton.setColour (juce::TextButton::buttonColourId, theme::ledAmber);
    generateButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff1d1b18));
    generateButton.onClick = [this] { generate(); };
    addAndMakeVisible (generateButton);

    techniqueBox.addItem ("Vibe recipe (4 techniques)", 1);
    for (int i = 1; i < core::numFlipAlgorithms; ++i)
        techniqueBox.addItem (core::flipAlgorithmName (static_cast<core::FlipAlgorithm> (i)), i + 1);
    techniqueBox.setSelectedId (1, juce::dontSendNotification);
    techniqueBox.setWantsKeyboardFocus (false);
    techniqueBox.setTooltip ("Vibe recipe: every concept uses another technique of the vibe.\n"
                             "A single technique: four variations of it.\n"
                             "Drum kit: kicks 1-4, snares 5-8, hats 9-12 (choke), percussion 13-16. Hybrid: drums 1-8, chops 9-16.\n"
                             "Key chops: one phrase on the scale of the key (pad 8 = original). Half / double speed: tape octave.\n"
                             "Short chops: quarter- and half-beat phrases (vocal-style; there is no vocal detection).");
    addAndMakeVisible (techniqueBox);

    preserveKey.setTooltip ("Keep the key: only octave shifts (Key chops stay on the scale).");
    preserveKey.setWantsKeyboardFocus (false);
    preserveKey.setColour (juce::ToggleButton::textColourId, theme::textOnDark);
    preserveKey.setColour (juce::ToggleButton::tickColourId, theme::ledAmber);
    addAndMakeVisible (preserveKey);

    for (auto* s : { &density, &creativity })
    {
        s->setRange (0.0, 100.0, 1.0);
        s->setWantsKeyboardFocus (false);
        s->setPopupDisplayEnabled (true, true, nullptr);
        s->setTextValueSuffix (" %");
        s->onValueChange = [this] { repaint(); };
        s->setColour (juce::Slider::thumbColourId, theme::ledAmber);
        s->setColour (juce::Slider::trackColourId, theme::ledAmber.withAlpha (0.8f));
        s->setColour (juce::Slider::backgroundColourId, theme::panelLine);
        addAndMakeVisible (s);
    }
    density.setValue (75.0, juce::dontSendNotification);
    density.setDoubleClickReturnValue (true, 75.0);
    density.setTooltip ("How many pads each concept fills: 4 to 16.");
    creativity.setValue (40.0, juce::dontSendNotification);
    creativity.setDoubleClickReturnValue (true, 40.0);
    creativity.setTooltip ("How free the flips are: less obvious parts, more pitch moves (+5, +7, -12 ...) and reverse.");

    for (int i = 0; i < numConcepts; ++i)
    {
        auto& r = rows[static_cast<size_t> (i)];
        r.play.setTooltip ("Preview: plays the concept's pads one after another, as they would sound. The pads stay as they are.");
        r.play.onClick = [this, i] { previewConcept (i); };
        r.lock.setTooltip ("Lock: GENERATE keeps this concept and renews the others.");
        r.lock.onClick = [this, i] { toggleLock (i); };
        r.apply.setTooltip ("Puts the whole concept on the pads of the current bank (one undo step). Locked cues keep their pads.");
        r.apply.onClick = [this, i] { applyConcept (i); };
        r.midi.setTooltip ("MIDI pattern of the concept (each pad once, quarter notes, at the tempo): click saves it to the "
                           "export folder, drag it into your DAW.");
        r.midi.onClick = [this, i] { (void) exportMidi (i); };
        r.midi.makeFile = [this, i] { return exportMidi (i); };
        for (juce::Button* b : { static_cast<juce::Button*> (&r.play), static_cast<juce::Button*> (&r.lock),
                                 static_cast<juce::Button*> (&r.apply), static_cast<juce::Button*> (&r.midi) })
        {
            styleDark (*b);
            addChildComponent (b);
        }
    }

    applyCheckedButton.setTooltip ("Puts only the checked pads of the selected concept on the pads (one undo step). "
                                   "Click the small pads to check or uncheck them.");
    applyCheckedButton.onClick = [this] { applyConcept (selected, true); };
    inputButton.setTooltip ("Sets the vibe's suggested recording medium as Source DNA (for all sources).");
    inputButton.onClick = [this]
    {
        auto dna = processor.getMediaDna();
        dna.type = core::flipVibeInfo (vibe).media;
        processor.setMediaDna (dna);
        summary = "Input set to " + juce::String (core::media::info (dna.type).name);
        repaint();
    };
    smartCutButton.setTooltip ("Slice the sample yourself: transients, equal slices or beat grid (SmartCut).");
    smartCutButton.onClick = [this] { if (onOpenSmartCut) onOpenSmartCut(); };
    for (auto* b : { &applyCheckedButton, &inputButton, &smartCutButton })
    {
        styleDark (*b);
        addAndMakeVisible (b);
    }

    doubleTempo.setTooltip ("Tempo detection can land on half or double the tempo: double it.");
    halfTempo.setTooltip ("Tempo detection can land on half or double the tempo: halve it.");
    doubleTempo.onClick = [this] { scaleTempo (2.0); };
    halfTempo.onClick = [this] { scaleTempo (0.5); };
    for (auto* b : { &doubleTempo, &halfTempo })
    {
        styleDark (*b);
        addChildComponent (b);
    }
    setVibe (core::FlipVibe::any);
    updateRows();
}

FlipPanel::~FlipPanel()
{
    stopTimer();
    generation->fetch_add (1);
    pool.removeAllJobs (true, 2000);
}

void FlipPanel::setAlgorithm (core::FlipAlgorithm a)
{
    techniqueBox.setSelectedId (static_cast<int> (a) + 1, juce::dontSendNotification);
}

void FlipPanel::setVibe (core::FlipVibe v)
{
    vibe = v;
    for (int i = 0; i < core::numFlipVibes; ++i)
        vibeButtons[static_cast<size_t> (i)].setToggleState (i == static_cast<int> (v), juce::dontSendNotification);
    inputButton.setButtonText ("INPUT: " + juce::String (core::media::info (core::flipVibeInfo (v).media).name).toUpperCase());
    repaint();
}

core::FlipSettings FlipPanel::settings() const
{
    core::FlipSettings s;
    s.algorithm = static_cast<core::FlipAlgorithm> (juce::jlimit (0, core::numFlipAlgorithms - 1, techniqueBox.getSelectedId() - 1));
    s.density = static_cast<float> (density.getValue() / 100.0);
    s.variation = static_cast<float> (creativity.getValue() / 100.0);
    s.seed = seed;
    s.vibe = vibe;
    s.preserveKey = preserveKey.getToggleState();
    return s;
}

double FlipPanel::stepSeconds() const
{
    if (analysis && analysis->bpm > 0.0)
    {
        double beat = 60.0 / analysis->bpm;
        while (beat < 0.3)
            beat *= 2.0;
        while (beat > 1.0)
            beat *= 0.5;
        return beat;
    }
    return 0.5;
}

void FlipPanel::poll()
{
    const auto* slot = processor.getActiveSlot();
    const auto asset = slot != nullptr ? slot->asset : nullptr;
    const bool ready = asset != nullptr && asset->isComplete();

    if (! ready)
    {
        if (analysedAsset != nullptr || analysis.has_value())
        {
            generation->fetch_add (1);
            analysedAsset = nullptr;
            analysis.reset();
            analysing = false;
            repaint();
        }
    }
    else if (asset != analysedAsset)
    {
        startAnalysis();
        concepts.clear(); // concepts belong to one sample
        locked = {};
        updateRows();
    }

    generateButton.setEnabled (asset != nullptr);
    doubleTempo.setVisible (analysis.has_value() && analysis->bpm > 0.0);
    halfTempo.setVisible (doubleTempo.isVisible());
}

void FlipPanel::startAnalysis()
{
    const auto* slot = processor.getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr)
        return;

    analysedAsset = slot->asset;
    analysis.reset();
    analysing = true;
    const auto gen = generation->fetch_add (1) + 1;
    repaint();

    pool.removeAllJobs (false, 0);
    pool.addJob ([asset = analysedAsset, gen, generationRef = generation, safe = juce::Component::SafePointer<FlipPanel> (this)]
    {
        if (generationRef->load() != gen)
            return;

        auto result = core::analyseSample (*asset, { 0, asset->framesAvailable() });

        juce::MessageManager::callAsync ([safe, gen, generationRef, result = std::move (result)]() mutable
        {
            if (safe != nullptr && generationRef->load() == gen)
                safe->analysisFinished (std::move (result));
        });
    });
}

void FlipPanel::analyseSynchronously()
{
    const auto* slot = processor.getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr || ! slot->asset->isComplete())
        return;
    generation->fetch_add (1);
    analysedAsset = slot->asset;
    analysisFinished (core::analyseSample (*analysedAsset, { 0, analysedAsset->framesAvailable() }));
}

void FlipPanel::analysisFinished (core::SampleAnalysis result)
{
    analysis = std::move (result);
    analysing = false;
    poll();
    repaint();

    if (pendingGenerate)
    {
        pendingGenerate = false;
        generate();
    }
}

void FlipPanel::scaleTempo (double factor)
{
    if (! analysis || analysis->bpm <= 0.0)
        return;
    const double bpm = analysis->bpm * factor;
    if (bpm < 40.0 || bpm > 320.0)
        return;
    analysis->bpm = bpm;
    analysis->beatFrames /= factor;
    repaint();
}

int FlipPanel::generate()
{
    const auto* slot = processor.getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr)
        return 0;

    if (! analysis || slot->asset != analysedAsset)
    {
        pendingGenerate = true;
        summary = "Analysing the whole sample...";
        repaint();
        return 0;
    }

    std::vector<const core::FlipResult*> keep (numConcepts, nullptr);
    for (int i = 0; i < numConcepts && i < static_cast<int> (concepts.size()); ++i)
        if (locked[static_cast<size_t> (i)])
            keep[static_cast<size_t> (i)] = &concepts[static_cast<size_t> (i)];

    auto made = core::generateConcepts (*analysedAsset, *analysis, settings(), numConcepts, keep);
    for (int i = 0; i < numConcepts; ++i)
        if (! locked[static_cast<size_t> (i)])
        {
            std::uint16_t mask = 0;
            for (const auto& c : made[static_cast<size_t> (i)].cues)
                mask = static_cast<std::uint16_t> (mask | (1u << c.pad));
            checked[static_cast<size_t> (i)] = mask;
        }
    concepts = std::move (made);
    seed = core::FlipRandom (seed).next(); // next click, next concepts
    summary = "4 concepts ready: preview, lock what you like, apply.";
    select (selected);
    updateRows();
    repaint();
    return static_cast<int> (concepts.size());
}

int FlipPanel::applyConcept (int index, bool checkedOnly)
{
    if (index < 0 || index >= static_cast<int> (concepts.size()))
        return 0;
    processor.stopFlipPreview();
    auto flip = concepts[static_cast<size_t> (index)];
    if (checkedOnly)
    {
        const auto mask = checked[static_cast<size_t> (index)];
        flip.cues.erase (std::remove_if (flip.cues.begin(), flip.cues.end(), [mask] (const core::FlipCue& c) { return (mask & (1u << c.pad)) == 0; }),
                         flip.cues.end());
    }
    const int bank = getBank ? getBank() : 0;
    const int made = processor.applyFlip (flip, bank);
    summary = juce::String (flip.title) + ": " + juce::String (made) + " pads, bank "
            + juce::String::charToString (static_cast<juce::juce_wchar> ('A' + bank)) + " (Undo takes it back)";
    repaint();
    return made;
}

void FlipPanel::previewConcept (int index)
{
    if (index < 0 || index >= static_cast<int> (concepts.size()))
        return;
    select (index);
    if (playing == index && processor.isFlipPreviewing())
    {
        processor.stopFlipPreview();
        playing = -1;
    }
    else
    {
        auto flip = concepts[static_cast<size_t> (index)];
        const auto mask = checked[static_cast<size_t> (index)];
        flip.cues.erase (std::remove_if (flip.cues.begin(), flip.cues.end(), [mask] (const core::FlipCue& c) { return (mask & (1u << c.pad)) == 0; }),
                         flip.cues.end());
        playing = processor.previewFlip (flip, stepSeconds()) > 0.0 ? index : -1;
        if (playing >= 0)
            startTimerHz (10);
    }
    updateRows();
}

void FlipPanel::timerCallback()
{
    if (! processor.isFlipPreviewing())
    {
        playing = -1;
        stopTimer();
        updateRows();
    }
    repaint (maskArea);
}

void FlipPanel::toggleLock (int index)
{
    if (index < 0 || index >= numConcepts)
        return;
    locked[static_cast<size_t> (index)] = ! locked[static_cast<size_t> (index)];
    updateRows();
}

void FlipPanel::setPadChecked (int index, int pad, bool on)
{
    if (index < 0 || index >= numConcepts || pad < 0 || pad > 15)
        return;
    auto& m = checked[static_cast<size_t> (index)];
    m = static_cast<std::uint16_t> (on ? (m | (1u << pad)) : (m & ~(1u << pad)));
    repaint();
}

juce::File FlipPanel::exportMidi (int index)
{
    if (index < 0 || index >= static_cast<int> (concepts.size()))
        return {};
    const auto file = processor.exportFlipMidi (concepts[static_cast<size_t> (index)], getBank ? getBank() : 0,
                                                analysis ? analysis->bpm : 0.0);
    summary = file.existsAsFile() ? "MIDI saved: Flips/" + file.getFileName() : juce::String ("MIDI could not be saved");
    repaint();
    return file;
}

void FlipPanel::select (int index)
{
    selected = juce::jlimit (0, numConcepts - 1, index);
    repaint();
}

void FlipPanel::updateRows()
{
    for (int i = 0; i < numConcepts; ++i)
    {
        auto& r = rows[static_cast<size_t> (i)];
        const bool has = i < static_cast<int> (concepts.size());
        for (juce::Button* b : { static_cast<juce::Button*> (&r.play), static_cast<juce::Button*> (&r.lock),
                                 static_cast<juce::Button*> (&r.apply), static_cast<juce::Button*> (&r.midi) })
            b->setVisible (has);
        r.play.setButtonText (playing == i ? juce::String::fromUTF8 ("\xe2\x96\xa0") : juce::String::fromUTF8 ("\xe2\x96\xb6"));
        r.lock.setToggleState (locked[static_cast<size_t> (i)], juce::dontSendNotification);
        r.midi.dragged = false;
    }
    applyCheckedButton.setEnabled (! concepts.empty());
    repaint();
}

void FlipPanel::mouseDown (const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    for (int i = 0; i < numConcepts && i < static_cast<int> (concepts.size()); ++i)
        if (rows[static_cast<size_t> (i)].area.contains (pos))
        {
            select (i);
            return;
        }

    if (maskArea.contains (pos) && selected < static_cast<int> (concepts.size()))
    {
        auto cells = maskArea.withTrimmedLeft (44);
        const int cw = cells.getWidth() / 16;
        const int pad = (pos.x - cells.getX()) / juce::jmax (1, cw);
        if (pad < 0 || pad > 15)
            return;
        const auto& flip = concepts[static_cast<size_t> (selected)];
        const bool exists = std::any_of (flip.cues.begin(), flip.cues.end(), [pad] (const core::FlipCue& c) { return c.pad == pad; });
        if (exists)
            setPadChecked (selected, pad, (checked[static_cast<size_t> (selected)] & (1u << pad)) == 0);
    }
}

juce::String FlipPanel::analysisText() const
{
    const auto* slot = processor.getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr)
        return "Load a sample to flip it";
    if (! slot->asset->isComplete())
        return "Waiting for the file to finish loading";
    if (analysing || ! analysis)
        return "Analysing the whole sample...";

    const auto& a = *analysis;
    juce::String t = a.drumLoop ? "Drum loop" : "Sample";
    t << " (" << juce::roundToInt ((a.drumLoop ? a.drumConfidence : 1.0f - a.drumConfidence) * 100.0f) << " %)";
    t << (a.bpm > 0.0 ? "  |  " + juce::String (a.bpm, 1) + " BPM" : juce::String ("  |  no steady tempo"));
    if (a.keyConfidence > 0.2f)
        t << "  |  " << core::keyName (a.keyRoot, a.minor);
    return t;
}

void FlipPanel::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (theme::panelLine);
    g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.0f);

    g.setColour (theme::ledAmber);
    g.setFont (theme::label (14.0f));
    g.drawText ("FLIP STUDIO", titleArea, juce::Justification::centredLeft);
    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (11.0f, false));
    g.drawText ("rule-based, no AI model", titleArea, juce::Justification::centredRight);

    g.setColour (theme::textOnDark);
    g.setFont (theme::label (11.5f, false));
    g.drawFittedText (analysisText(), infoArea.withTrimmedRight (doubleTempo.isVisible() ? 74 : 0), juce::Justification::centredLeft, 1);

    g.setFont (theme::label (11.0f));
    g.setColour (theme::textOnDarkMuted);
    g.drawText ("TECHNIQUE", techLabel, juce::Justification::centredLeft);
    g.drawText ("DENSITY", densityLabel, juce::Justification::centredLeft);
    g.drawText ("CREATIVITY", creativityLabel, juce::Justification::centredLeft);
    g.setColour (theme::textOnDark);
    g.setFont (theme::value (11.0f));
    const int pads = juce::jlimit (4, 16, 4 + juce::roundToInt (density.getValue() / 100.0 * 12.0));
    g.drawText (juce::String (pads) + " pads", densityLabel, juce::Justification::centredRight);
    g.drawText (juce::String (juce::roundToInt (creativity.getValue())) + " %", creativityLabel, juce::Justification::centredRight);

    // Concept rows.
    for (int i = 0; i < numConcepts; ++i)
    {
        const auto& row = rows[static_cast<size_t> (i)];
        auto r = row.area;
        const bool has = i < static_cast<int> (concepts.size());
        g.setColour (i == selected && has ? theme::panelGraphite.brighter (0.15f) : theme::panelGraphite);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        if (i == selected && has)
        {
            g.setColour (conceptColour (i).withAlpha (0.8f));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
        }
        auto badge = r.removeFromLeft (22).reduced (3, 6);
        g.setColour (has ? conceptColour (i) : theme::ledOff);
        g.fillRoundedRectangle (badge.toFloat(), 3.0f);
        g.setColour (juce::Colour (0xff1d1b18));
        g.setFont (theme::label (12.0f));
        g.drawText (juce::String (i + 1), badge, juce::Justification::centred);

        auto text = r.withTrimmedLeft (4).withRight (row.play.getX() - 4);
        if (! has)
        {
            g.setColour (theme::textOnDarkMuted);
            g.setFont (theme::label (11.0f, false));
            g.drawText ("Concept " + juce::String (i + 1), text, juce::Justification::centredLeft);
            continue;
        }
        const auto& f = concepts[static_cast<size_t> (i)];
        g.setColour (theme::textOnDark);
        g.setFont (theme::label (11.5f));
        g.drawFittedText (juce::String (f.title),
                          text.removeFromTop (text.getHeight() / 2 + 1), juce::Justification::bottomLeft, 1);
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (10.0f, false));
        g.drawFittedText (juce::String (f.cues.size()) + " pads  " + juce::String (f.summary), text, juce::Justification::topLeft, 1);
    }

    // Pads of the selected concept: lit = checked (APPLY CHECKED and preview use them).
    if (! maskArea.isEmpty())
    {
        auto m = maskArea;
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (10.5f));
        g.drawText ("PADS " + juce::String (selected + 1), m.removeFromLeft (44), juce::Justification::centredLeft);
        const int cw = m.getWidth() / 16;
        const auto* flip = selected < static_cast<int> (concepts.size()) ? &concepts[static_cast<size_t> (selected)] : nullptr;
        for (int p = 0; p < 16; ++p)
        {
            auto cell = juce::Rectangle<int> (m.getX() + p * cw, m.getY(), cw, m.getHeight()).reduced (1, 2).toFloat();
            const bool exists = flip != nullptr && std::any_of (flip->cues.begin(), flip->cues.end(), [p] (const core::FlipCue& c) { return c.pad == p; });
            const bool on = exists && (checked[static_cast<size_t> (selected)] & (1u << p)) != 0;
            g.setColour (on ? conceptColour (selected) : exists ? conceptColour (selected).withAlpha (0.25f) : theme::ledOff.withAlpha (0.5f));
            g.fillRoundedRectangle (cell, 2.0f);
        }
    }

    if (summary.isNotEmpty())
    {
        g.setColour (theme::ledSage);
        g.setFont (theme::label (10.5f, false));
        g.drawFittedText (summary, statusArea, juce::Justification::centredLeft, 1);
    }
}

void FlipPanel::resized()
{
    auto r = getLocalBounds().reduced (8, 5);
    titleArea = r.removeFromTop (16);
    auto info = r.removeFromTop (18);
    halfTempo.setBounds (info.removeFromRight (34).reduced (0, 1));
    info.removeFromRight (4);
    doubleTempo.setBounds (info.removeFromRight (34).reduced (0, 1));
    infoArea = r.withHeight (18).withY (titleArea.getBottom());
    r.removeFromTop (3);

    // Vibes: 2 rows of 5.
    for (int row = 0; row < 2; ++row)
    {
        auto line = r.removeFromTop (21);
        const int w = (line.getWidth() - 4 * 3) / 5;
        for (int k = 0; k < 5; ++k)
        {
            vibeButtons[static_cast<size_t> (row * 5 + k)].setBounds (line.removeFromLeft (w));
            line.removeFromLeft (3);
        }
        r.removeFromTop (3);
    }
    r.removeFromTop (1);

    auto tech = r.removeFromTop (22);
    techLabel = tech.removeFromLeft (70);
    preserveKey.setBounds (tech.removeFromRight (88));
    tech.removeFromRight (4);
    techniqueBox.setBounds (tech);
    r.removeFromTop (3);

    auto sliders = r.removeFromTop (28);
    auto left = sliders.removeFromLeft (sliders.getWidth() / 2 - 6);
    sliders.removeFromLeft (12);
    densityLabel = left.removeFromTop (12);
    density.setBounds (left);
    creativityLabel = sliders.removeFromTop (12);
    creativity.setBounds (sliders);
    r.removeFromTop (3);

    generateButton.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);

    auto bottom = r.removeFromBottom (20);
    smartCutButton.setBounds (bottom.removeFromLeft (96));
    bottom.removeFromLeft (4);
    inputButton.setBounds (bottom.removeFromLeft (130));
    r.removeFromBottom (2);
    statusArea = r.removeFromBottom (14);
    r.removeFromBottom (1);

    auto mask = r.removeFromBottom (20);
    applyCheckedButton.setBounds (mask.removeFromRight (100).reduced (0, 1));
    mask.removeFromRight (6);
    maskArea = mask;
    r.removeFromBottom (3);

    const int rowH = juce::jmin (34, (r.getHeight() - 3 * 3) / numConcepts);
    for (int i = 0; i < numConcepts; ++i)
    {
        auto& row = rows[static_cast<size_t> (i)];
        row.area = r.removeFromTop (rowH);
        r.removeFromTop (3);
        auto a = row.area.reduced (3, 4);
        row.midi.setBounds (a.removeFromRight (40));
        a.removeFromRight (3);
        row.apply.setBounds (a.removeFromRight (50));
        a.removeFromRight (3);
        row.lock.setBounds (a.removeFromRight (42));
        a.removeFromRight (3);
        row.play.setBounds (a.removeFromRight (26));
    }
}

} // namespace samplex
