#include "HeritagePanel.h"

#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    constexpr core::HeritageModel models[] = { core::HeritageModel::off, core::HeritageModel::h60, core::HeritageModel::h950,
                                               core::HeritageModel::h1200, core::HeritageModel::h3000, core::HeritageModel::custom };
    const char* modelLabels[] = { "Off", "60", "950", "1200", "3000", "DNA" };

    // 33 1/3 -> 45 RPM: 45 / 33.333 = 1.35 = +5.196 semitones.
    const float rpmSemitones = static_cast<float> (12.0 * std::log2 (45.0 / (100.0 / 3.0)));
}

HeritagePanel::HeritagePanel (SampleXProcessor& p) : processor (p)
{
    for (size_t i = 0; i < modelButtons.size(); ++i)
    {
        auto& b = modelButtons[i];
        b.setButtonText (modelLabels[i]);
        b.setClickingTogglesState (false);
        b.setWantsKeyboardFocus (false);
        const auto info = core::heritage::info (models[i]);
        b.setTooltip (juce::String (info.name) + (juce::String (info.inspiredBy).isNotEmpty() ? juce::String (", ") + info.inspiredBy : juce::String()) + ". " + info.summary);
        b.onClick = [this, i] { chooseModel (models[i]); };
        SampleXLookAndFeel::setDarkKey (b);
        addAndMakeVisible (b);
    }

    setupKnob (rate, "Rate", 4000.0, 48000.0, 10.0, 26040.0);
    rate.slider.setSkewFactorFromMidPoint (20000.0);
    rate.slider.setTextValueSuffix (" Hz");
    rate.slider.setTooltip ("Sample rate of the virtual converter. Lower = darker, more aliasing.");
    rate.slider.onValueChange = [this] { apply ([this] (auto& d) { d.rate = rate.slider.getValue(); }); };

    setupKnob (bits, "Bits", 4.0, 16.0, 1.0, 12.0);
    bits.slider.setTextValueSuffix (" bit");
    bits.slider.setTooltip ("Converter resolution (no dither, like the originals).");
    bits.slider.onValueChange = [this] { apply ([this] (auto& d) { d.bits = static_cast<int> (bits.slider.getValue()); }); };

    setupKnob (drive, "Drive", 0.0, 24.0, 0.1, 0.0);
    drive.slider.setTextValueSuffix (" dB");
    drive.slider.setTooltip ("Input stage driven hot before the converter (soft saturation). 0 = clean.");
    drive.slider.onValueChange = [this] { apply ([this] (auto& d) { d.driveDb = static_cast<float> (drive.slider.getValue()); }); };

    setupKnob (recPitch, "Rec Pitch", -24.0, 24.0, 0.01, 0.0);
    recPitch.slider.setTextValueSuffix (" st");
    recPitch.slider.setTooltip ("Pitch while sampling. Sample faster (+) and play the cue back down with Pitch: "
                                "less sampling time used and the grainy sound of the classic 45 RPM trick.");
    recPitch.slider.onValueChange = [this] { apply ([this] (auto& d) { d.recordSemitones = static_cast<float> (recPitch.slider.getValue()); }); };

    setupKnob (filter, "Filter", 0.0, 20000.0, 10.0, 0.0);
    filter.slider.setSkewFactorFromMidPoint (2500.0);
    filter.slider.textFromValueFunction = [] (double v) { return v < 200.0 ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " Hz"; };
    filter.slider.setTooltip ("Low-pass after the converter (2-pole, resonant). Off at the left.");
    filter.slider.onValueChange = [this]
    {
        apply ([this] (auto& d) { const auto v = static_cast<float> (filter.slider.getValue()); d.outputFilterHz = v < 200.0f ? 0.0f : v; });
    };

    setupKnob (reso, "Reso", 0.0, 100.0, 1.0, 0.0);
    reso.slider.setTextValueSuffix (" %");
    reso.slider.onValueChange = [this] { apply ([this] (auto& d) { d.outputResonance = static_cast<float> (reso.slider.getValue() / 100.0); }); };

    rpmButton.setTooltip ("Sets Rec Pitch to +5.2 semitones (33 1/3 to 45 RPM) and Pitch to -5.2 so the cue keeps its key.");
    rpmButton.onClick = [this]
    {
        const auto* cue = processor.getCues().find (shownCue);
        if (cue == nullptr || ! cue->playback.heritage.isActive())
            return;
        auto pb = cue->playback;
        const bool on = std::abs (pb.heritage.recordSemitones - rpmSemitones) > 0.01f;
        const float old = pb.heritage.recordSemitones;
        pb.heritage.recordSemitones = on ? rpmSemitones : 0.0f;
        pb.pitchSemitones -= pb.heritage.recordSemitones - old;  // compensate so the key stays
        if (pb.heritage.model != core::HeritageModel::custom && ! (pb.heritage == core::heritage::preset (pb.heritage.model)))
        { /* stays a modified model */ }
        pb.sanitise();
        processor.setCuePlayback (shownCue, pb);
    };

    curveBox.addItemList ({ "Linear", "Companded" }, 1);
    curveBox.setTooltip ("Converter curve. Companded = finer steps when quiet (our hypothesis for 12-bit nonlinear machines).");
    curveBox.onChange = [this] { apply ([this] (auto& d) { d.quantizer = static_cast<core::HeritageQuantizer> (curveBox.getSelectedId() - 1); }); };

    inputBox.addItemList ({ "Input: Clean", "Input: Steep", "Input: None (alias)" }, 1);
    inputBox.setTooltip ("Anti-aliasing before sampling. Clean = ideal, Steep = 6-pole analogue style, None = aliasing on purpose.");
    inputBox.onChange = [this] { apply ([this] (auto& d) { d.inputFilter = static_cast<core::HeritageInputFilter> (inputBox.getSelectedId() - 1); }); };

    dacBox.addItemList ({ "DAC: Smooth", "DAC: Drop-sample", "DAC: Variable clock" }, 1);
    dacBox.setTooltip ("Smooth = reconstruction filter. Drop-sample = fixed clock, pitch by skipping samples, no filter (bright images). "
                       "Variable clock = the clock follows the pitch, no filter.");
    dacBox.onChange = [this] { apply ([this] (auto& d) { d.dac = static_cast<core::HeritageDac> (dacBox.getSelectedId() - 1); }); };

    for (auto* c : { &curveBox, &inputBox, &dacBox })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (*c);
    }

    for (auto* b : { &rpmButton, &closeButton })
    {
        b->setWantsKeyboardFocus (false);
        SampleXLookAndFeel::setDarkKey (*b);
        addAndMakeVisible (*b);
    }
    closeButton.onClick = [this] { close(); };
}

void HeritagePanel::setupKnob (Knob& k, const juce::String& name, double min, double max, double step, double def)
{
    k.name = name;
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, def);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 16);
    k.slider.setColour (juce::Slider::textBoxTextColourId, theme::textOnDark);
    k.slider.setWantsKeyboardFocus (false);
    k.slider.onDragStart = [this] { processor.beginCueEditGesture(); };
    k.slider.onDragEnd = [this] { processor.endCueEditGesture(); };
    addAndMakeVisible (k.slider);
}

void HeritagePanel::open()
{
    opened = true;
    setVisible (true);
    refresh();
}

void HeritagePanel::close()
{
    if (! opened)
        return;
    opened = false;
    setVisible (false);
    if (onClosed)
        onClosed();
}

void HeritagePanel::chooseModel (core::HeritageModel model)
{
    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    if (cue == nullptr)
        return;

    auto pb = cue->playback;

    if (model == core::HeritageModel::custom)
    {
        // DNA: start from what is set now (or the 1200 values when off).
        if (! pb.heritage.isActive())
            pb.heritage = core::heritage::preset (core::HeritageModel::custom);
        pb.heritage.model = core::HeritageModel::custom;
    }
    else
    {
        const float rec = pb.heritage.recordSemitones;
        pb.heritage = core::heritage::preset (model);
        pb.heritage.recordSemitones = model == core::HeritageModel::off ? 0.0f : rec; // the 45 RPM choice survives a model change
        if (model == core::HeritageModel::off)
            pb.pitchSemitones += rec; // undo the 45 RPM compensation
    }

    pb.sanitise();
    shownCue = cue->id;
    processor.setCuePlayback (cue->id, pb);
    refresh();
}

void HeritagePanel::apply (const std::function<void (core::HeritageDna&)>& change)
{
    if (updating)
        return;

    const auto* cue = processor.getCues().find (shownCue);
    if (cue == nullptr || ! cue->playback.heritage.isActive())
        return;

    auto pb = cue->playback;
    change (pb.heritage);
    pb.sanitise();
    processor.setCuePlayback (shownCue, pb);
}

void HeritagePanel::setEnabledControls (bool on)
{
    for (auto* k : { &rate, &bits, &drive, &recPitch, &filter, &reso })
        k->slider.setEnabled (on);
    for (auto* c : { &curveBox, &inputBox, &dacBox })
        c->setEnabled (on);
    rpmButton.setEnabled (on);
}

void HeritagePanel::refresh()
{
    if (! opened)
        return;

    shownCue = processor.getSelectedCue();
    const auto* cue = processor.getCues().find (shownCue);
    const bool locked = cue != nullptr && cue->locked;

    for (size_t i = 0; i < modelButtons.size(); ++i)
    {
        modelButtons[i].setToggleState (cue != nullptr && cue->playback.heritage.model == models[i], juce::dontSendNotification);
        modelButtons[i].setEnabled (cue != nullptr && ! locked);
    }

    const bool active = cue != nullptr && cue->playback.heritage.isActive() && ! locked;
    setEnabledControls (active);

    if (cue != nullptr)
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        const auto& d = cue->playback.heritage.isActive() ? cue->playback.heritage : core::heritage::preset (core::HeritageModel::h1200);
        const auto set = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown()) s.setValue (v, juce::dontSendNotification); };
        set (rate.slider, d.rate);
        set (bits.slider, d.bits);
        set (drive.slider, d.driveDb);
        set (recPitch.slider, d.recordSemitones);
        set (filter.slider, d.outputFilterHz);
        set (reso.slider, d.outputResonance * 100.0);
        curveBox.setSelectedId (static_cast<int> (d.quantizer) + 1, juce::dontSendNotification);
        inputBox.setSelectedId (static_cast<int> (d.inputFilter) + 1, juce::dontSendNotification);
        dacBox.setSelectedId (static_cast<int> (d.dac) + 1, juce::dontSendNotification);
        rpmButton.setToggleState (std::abs (d.recordSemitones - rpmSemitones) < 0.01f, juce::dontSendNotification);
    }

    repaint();
}

void HeritagePanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    g.setColour (theme::panelLine);
    for (int x : separators)
        g.drawVerticalLine (x, 10.0f, static_cast<float> (getHeight() - 10));

    auto info = infoArea;
    g.setColour (theme::ledAmber);
    g.setFont (theme::heading (20.0f));
    g.drawText ("HERITAGE", info.removeFromTop (24), juce::Justification::topLeft);

    const auto* cue = processor.getCues().find (shownCue);

    if (cue == nullptr)
    {
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (13.0f, false));
        g.drawFittedText ("Select a cue (click its bar or a pad) to give it a machine character.", info, juce::Justification::topLeft, 4);
        return;
    }

    const auto& d = cue->playback.heritage;
    const auto mi = core::heritage::info (d.model);
    const bool modified = d.isActive() && d.model != core::HeritageModel::custom && ! (d == core::heritage::preset (d.model));
    juce::String rec;
    if (d.isActive())
    {
        auto pure = core::heritage::preset (d.model);
        pure.recordSemitones = d.recordSemitones; // the 45 RPM choice does not count as a change
        if (d.model != core::HeritageModel::custom && d == pure && std::abs (d.recordSemitones) > 0.01f)
            rec = "  +45";
    }

    g.setColour (theme::textOnDark);
    g.setFont (theme::label (16.0f));
    g.drawText ("CUE " + juce::String (cue->id.value) + ":  " + juce::String (mi.name).toUpperCase() + (modified && rec.isEmpty() ? " (MODIFIED)" : rec),
                info.removeFromTop (20), juce::Justification::centredLeft, true);

    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.5f, false));
    juce::String text;
    if (juce::String (mi.inspiredBy).isNotEmpty())
        text << mi.inspiredBy << " (not affiliated). ";
    text << mi.summary << ".";
    if (cue->locked)
        text << "\nCue is locked.";
    else if (d.isActive() && processor.isHeritageRendering (cue->id))
        text << "\nSampling into the machine... (plays clean until ready)";
    g.drawFittedText (text, info.removeFromTop (54), juce::Justification::topLeft, 4);

    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.0f));
    const int knobW = knobLabels.getWidth() / 6;
    int x = knobLabels.getX();
    for (const auto* k : { &rate, &bits, &drive, &recPitch, &filter, &reso })
    {
        g.drawText (k->name.toUpperCase(), juce::Rectangle<int> (x, knobLabels.getY(), knobW, knobLabels.getHeight()), juce::Justification::centred);
        x += knobW;
    }
}

void HeritagePanel::resized()
{
    separators.clear();
    auto r = getLocalBounds().reduced (14, 10);

    infoArea = r.removeFromLeft (270);
    r.removeFromLeft (10);
    separators.push_back (r.getX());
    r.removeFromLeft (12);

    // Machine buttons: 2 rows of 3, like a selector.
    auto machines = r.removeFromLeft (204);
    auto rowA = machines.removeFromTop (machines.getHeight() / 2).reduced (0, 6);
    auto rowB = machines.reduced (0, 6);
    for (size_t i = 0; i < 6; ++i)
    {
        auto& row = i < 3 ? rowA : rowB;
        modelButtons[i].setBounds (row.removeFromLeft (64));
        row.removeFromLeft (4);
    }

    r.removeFromLeft (10);
    separators.push_back (r.getX());
    r.removeFromLeft (8);

    auto right = r.removeFromRight (190);
    separators.push_back (right.getX() - 8);
    auto combos = right;
    comboLabelArea = combos;
    for (auto* c : { &curveBox, &inputBox, &dacBox })
    {
        c->setBounds (combos.removeFromTop (28));
        combos.removeFromTop (6);
    }
    auto btnRow = combos.removeFromTop (24);
    rpmButton.setBounds (btnRow.removeFromLeft (92));
    btnRow.removeFromLeft (6);
    closeButton.setBounds (btnRow);

    r.removeFromRight (8);
    knobLabels = r.removeFromTop (18);
    const int knobW = r.getWidth() / 6;
    for (auto* k : { &rate, &bits, &drive, &recPitch, &filter, &reso })
        k->slider.setBounds (r.removeFromLeft (knobW).reduced (4, 0));
}

} // namespace samplex
