#include "FlipPanel.h"

#include "Theme.h"

namespace samplex
{

namespace
{
    const core::FlipAlgorithm algorithms[] = { core::FlipAlgorithm::automatic, core::FlipAlgorithm::drumKit,
                                               core::FlipAlgorithm::melodicChop, core::FlipAlgorithm::reorder };
}

FlipPanel::FlipPanel (SampleXProcessor& p) : processor (p)
{
    seed = static_cast<std::uint32_t> (juce::Random::getSystemRandom().nextInt()) | 1u;

    generateButton.setTooltip ("Analyses the whole sample and puts a new flip on the pads of the current bank "
                               "(one undo step). Every click is a new variation.");
    generateButton.setWantsKeyboardFocus (false);
    generateButton.setColour (juce::TextButton::buttonColourId, theme::ledAmber);
    generateButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff1d1b18));
    generateButton.onClick = [this] { generate(); };
    addAndMakeVisible (generateButton);

    const char* tips[] = {
        "Drum loops become a drum kit, everything else a melodic chop.",
        "Kicks on pads 1-4, snares/claps on 5-8, hi-hats on 9-12 (they choke each other), percussion on 13-16.",
        "Musical phrases on the beat grid, the strongest parts of the sample, in time order.",
        "The whole sample in equal beat slices, shuffled across the pads.",
    };
    for (int i = 0; i < 4; ++i)
    {
        auto* b = algoButtons.add (new juce::ToggleButton (core::flipAlgorithmName (algorithms[i])));
        b->setRadioGroupId (0x5f11);
        b->setTooltip (tips[i]);
        b->setWantsKeyboardFocus (false);
        b->setColour (juce::ToggleButton::textColourId, theme::textOnDark);
        b->setColour (juce::ToggleButton::tickColourId, theme::ledAmber);
        b->onClick = [this] { repaint(); };
        addAndMakeVisible (b);
    }
    algoButtons[0]->setToggleState (true, juce::dontSendNotification);

    for (auto* s : { &density, &variation })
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
    density.setTooltip ("How many pads the flip fills: 4 to 16.");
    variation.setValue (30.0, juce::dontSendNotification);
    variation.setDoubleClickReturnValue (true, 30.0);
    variation.setTooltip ("How free the flip is: more variation picks less obvious parts and adds pitch (+5, +7, -12 ...) and reverse.");

    smartCutButton.setTooltip ("Slice the sample yourself: transients, equal slices or beat grid (SmartCut).");
    smartCutButton.setWantsKeyboardFocus (false);
    smartCutButton.onClick = [this] { if (onOpenSmartCut) onOpenSmartCut(); };
    addAndMakeVisible (smartCutButton);

    doubleTempo.setTooltip ("Tempo detection can land on half or double the tempo: double it.");
    halfTempo.setTooltip ("Tempo detection can land on half or double the tempo: halve it.");
    doubleTempo.onClick = [this] { scaleTempo (2.0); };
    halfTempo.onClick = [this] { scaleTempo (0.5); };
    for (auto* b : { &doubleTempo, &halfTempo })
    {
        b->setWantsKeyboardFocus (false);
        addChildComponent (b);
    }
}

FlipPanel::~FlipPanel()
{
    generation->fetch_add (1);
    pool.removeAllJobs (true, 2000);
}

void FlipPanel::setAlgorithm (core::FlipAlgorithm a)
{
    for (int i = 0; i < 4; ++i)
        algoButtons[i]->setToggleState (algorithms[i] == a, juce::dontSendNotification);
}

core::FlipSettings FlipPanel::settings() const
{
    core::FlipSettings s;
    for (int i = 0; i < 4; ++i)
        if (algoButtons[i]->getToggleState())
            s.algorithm = algorithms[i];
    s.density = static_cast<float> (density.getValue() / 100.0);
    s.variation = static_cast<float> (variation.getValue() / 100.0);
    s.seed = seed;
    return s;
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
        startAnalysis();

    const bool enabled = asset != nullptr;
    generateButton.setEnabled (enabled);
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

    const auto flip = core::generateFlip (*analysedAsset, *analysis, settings());
    const int bank = getBank ? getBank() : 0;
    const int made = processor.applyFlip (flip, bank);
    summary = juce::String (flip.summary) + " -> " + juce::String (made) + " pads, bank " + juce::String::charToString (static_cast<juce::juce_wchar> ('A' + bank));
    seed = core::FlipRandom (seed).next(); // next click, next variation
    repaint();
    return made;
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
    g.drawText ("SAMPLE FLIP", titleArea, juce::Justification::centredLeft);
    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (11.0f, false));
    g.drawText ("rule-based analysis", titleArea, juce::Justification::centredRight);

    g.setFont (theme::label (12.0f));
    g.setColour (theme::textOnDarkMuted);
    g.drawText ("ALGORITHM", algoLabel, juce::Justification::centredLeft);
    g.drawText ("DENSITY", densityLabel, juce::Justification::centredLeft);
    g.drawText ("VARIATION", variationLabel, juce::Justification::centredLeft);
    g.setColour (theme::textOnDark);
    g.setFont (theme::value (11.5f));
    const int pads = juce::jlimit (4, 16, 4 + juce::roundToInt (density.getValue() / 100.0 * 12.0));
    g.drawText (juce::String (pads) + " pads", densityLabel, juce::Justification::centredRight);
    g.drawText (juce::String (juce::roundToInt (variation.getValue())) + " %", variationLabel, juce::Justification::centredRight);

    auto info = infoArea;
    g.setColour (theme::textOnDark);
    g.setFont (theme::label (12.0f, false));
    g.drawFittedText (analysisText(), info.removeFromTop (16), juce::Justification::centredLeft, 1);
    if (analysis && analysis->drumLoop)
    {
        g.setColour (theme::textOnDarkMuted);
        g.drawFittedText (juce::String (analysis->count (core::HitClass::kick)) + " kick, "
                              + juce::String (analysis->count (core::HitClass::snare)) + " snare/clap, "
                              + juce::String (analysis->count (core::HitClass::hat)) + " hat, "
                              + juce::String (analysis->count (core::HitClass::perc) + analysis->count (core::HitClass::tonal)) + " other",
                          info.removeFromTop (15), juce::Justification::centredLeft, 1);
    }
    if (summary.isNotEmpty())
    {
        g.setColour (theme::ledSage);
        g.drawFittedText (summary, info, juce::Justification::topLeft, 2);
    }
}

void FlipPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    titleArea = r.removeFromTop (20);
    r.removeFromTop (4);
    generateButton.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);

    algoLabel = r.removeFromTop (16);
    auto grid = r.removeFromTop (44);
    const int half = grid.getWidth() / 2;
    for (int i = 0; i < 4; ++i)
        algoButtons[i]->setBounds (grid.getX() + (i % 2) * half, grid.getY() + (i / 2) * 22, half, 22);
    r.removeFromTop (4);

    densityLabel = r.removeFromTop (15);
    density.setBounds (r.removeFromTop (18));
    variationLabel = r.removeFromTop (15);
    variation.setBounds (r.removeFromTop (18));
    r.removeFromTop (6);

    auto bottom = r.removeFromBottom (24);
    smartCutButton.setBounds (bottom.removeFromLeft (juce::jmin (110, bottom.getWidth() / 2)));
    halfTempo.setBounds (bottom.removeFromRight (34));
    bottom.removeFromRight (4);
    doubleTempo.setBounds (bottom.removeFromRight (34));
    r.removeFromBottom (4);
    infoArea = r;
}

} // namespace samplex
