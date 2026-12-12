#include "SmartCutPanel.h"

#include "LookAndFeel.h"
#include "Theme.h"
#include "WaveformView.h"

#include "samplex/core/SmartCut.h"

namespace samplex
{

namespace
{
    const double beatSteps[] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
    const char* beatNames[] = { "1/16 note", "1/8 note", "1/4 note (beat)", "2 beats", "1 bar", "2 bars", "4 bars" };
}

SmartCutPanel::SmartCutPanel (SampleXProcessor& p, WaveformView& w) : processor (p), waveform (w)
{
    modeBox.addItemList ({ "Transients", "Equal slices", "Beat grid" }, 1);
    modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.setTooltip ("Transients: a cut before every detected hit. Equal slices: the range in equal parts. "
                        "Beat grid: a cut every note value at the host tempo (120 BPM without a host).");
    modeBox.onChange = [this] { updateVisibility(); scheduleAnalysis(); };

    for (int i = 0; i < 7; ++i)
        beatsBox.addItem (beatNames[i], i + 1);
    beatsBox.setSelectedId (3, juce::dontSendNotification);
    beatsBox.onChange = [this] { scheduleAnalysis(); };

    sensitivity.setRange (0.0, 100.0, 1.0);
    sensitivity.setValue (50.0, juce::dontSendNotification);
    sensitivity.setDoubleClickReturnValue (true, 50.0);
    sensitivity.setTextValueSuffix (" %");
    sensitivity.setTooltip ("Higher finds quieter hits too.");
    sensitivity.onValueChange = [this] { scheduleAnalysis(); };

    slices.setRange (2.0, 64.0, 1.0);
    slices.setValue (8.0, juce::dontSendNotification);
    slices.setDoubleClickReturnValue (true, 8.0);
    slices.onValueChange = [this] { scheduleAnalysis(); };

    for (auto* s : { &sensitivity, &slices })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
        s->setColour (juce::Slider::textBoxTextColourId, theme::textOnDark);
    }

    applyButton.setTooltip ("Turns the preview into cues on the next free notes (one undo step).");
    applyButton.onClick = [this] { apply(); };
    cancelButton.onClick = [this] { close(); };

    for (juce::Component* c : { static_cast<juce::Component*> (&modeBox), static_cast<juce::Component*> (&beatsBox),
                                static_cast<juce::Component*> (&sensitivity), static_cast<juce::Component*> (&slices),
                                static_cast<juce::Component*> (&applyButton), static_cast<juce::Component*> (&cancelButton) })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }

    SampleXLookAndFeel::setDarkKey (cancelButton);
    updateVisibility();
}

SmartCutPanel::~SmartCutPanel()
{
    stopTimer();
    generation->fetch_add (1);
    pool.removeAllJobs (true, 10'000);
}

void SmartCutPanel::open()
{
    opened = true;
    lastSelection = waveform.getSelection();
    lastSource = processor.getActiveSourceId().value;
    setVisible (true);
    analyse();
}

void SmartCutPanel::close()
{
    if (! opened)
        return;

    opened = false;
    stopTimer();
    generation->fetch_add (1); // drop a running analysis
    analysing = false;
    cuts.clear();
    waveform.setCutPreview ({}, std::nullopt);
    setVisible (false);

    if (onClosed)
        onClosed();
}

void SmartCutPanel::poll()
{
    if (! opened)
        return;

    const auto* slot = processor.getActiveSlot();
    const bool complete = slot != nullptr && slot->asset != nullptr && slot->asset->isComplete();
    const auto sel = waveform.getSelection();
    const bool selectionChanged = sel.has_value() != lastSelection.has_value()
                               || (sel && (sel->start != lastSelection->start || sel->end != lastSelection->end));

    if (selectionChanged || processor.getActiveSourceId().value != lastSource || complete != lastComplete)
    {
        lastSelection = sel;
        lastSource = processor.getActiveSourceId().value;
        scheduleAnalysis();
    }
}

void SmartCutPanel::setRequest (const SampleXProcessor::SmartCutRequest& r)
{
    modeBox.setSelectedId (static_cast<int> (r.mode) + 1, juce::dontSendNotification);
    sensitivity.setValue (r.sensitivity * 100.0, juce::dontSendNotification);
    slices.setValue (r.slices, juce::dontSendNotification);

    for (int i = 0; i < 7; ++i)
        if (std::abs (beatSteps[i] - r.beats) < 1e-9)
            beatsBox.setSelectedId (i + 1, juce::dontSendNotification);

    updateVisibility();
    analyse();
}

SampleXProcessor::SmartCutRequest SmartCutPanel::currentRequest() const
{
    SampleXProcessor::SmartCutRequest r;
    r.mode = static_cast<SampleXProcessor::SmartCutMode> (juce::jmax (0, modeBox.getSelectedId() - 1));
    r.range = waveform.getSelection();
    r.sensitivity = static_cast<float> (sensitivity.getValue() / 100.0);
    r.slices = static_cast<int> (slices.getValue());
    r.beats = beatSteps[juce::jlimit (0, 6, beatsBox.getSelectedId() - 1)];
    return r;
}

void SmartCutPanel::scheduleAnalysis()
{
    if (opened)
        startTimer (120); // debounce knob drags
}

void SmartCutPanel::timerCallback()
{
    stopTimer();
    analyse();
}

void SmartCutPanel::analyse()
{
    const auto request = currentRequest();
    range = processor.smartCutRange (request);
    shownMode = request.mode;
    shownRangeIsSelection = request.range.has_value();
    const auto gen = generation->fetch_add (1) + 1;

    const auto* slot = processor.getActiveSlot();
    lastComplete = slot != nullptr && slot->asset != nullptr && slot->asset->isComplete();

    // Transient analysis of long ranges (about 0.4 s per minute in a Release build) runs in the
    // background; short ranges and the grid modes are immediate.
    const bool background = lastComplete && request.mode == SampleXProcessor::SmartCutMode::transients
                         && static_cast<double> (range.length()) > slot->asset->sampleRate() * 20.0;

    if (! background)
    {
        analysing = false;
        cuts = processor.analyseSmartCut (request);
        showResult();
        return;
    }

    analysing = true;
    cuts.clear();
    showResult();

    auto resolved = request;
    resolved.range = range;
    resolved.bpm = processor.getHostTempo();
    pool.removeAllJobs (false, 0);
    pool.addJob ([asset = slot->asset, resolved, gen, generationRef = generation, safe = juce::Component::SafePointer<SmartCutPanel> (this)]
    {
        if (generationRef->load() != gen)
            return;

        auto result = SampleXProcessor::computeSmartCut (*asset, resolved);

        juce::MessageManager::callAsync ([safe, gen, generationRef, result = std::move (result)]() mutable
        {
            if (safe == nullptr || generationRef->load() != gen)
                return;
            safe->cuts = std::move (result);
            safe->analysing = false;
            safe->showResult();
        });
    });
}

void SmartCutPanel::showResult()
{
    const auto* slot = processor.getActiveSlot();

    if (slot == nullptr || slot->asset == nullptr)
        resultText = "No source loaded";
    else if (! lastComplete)
        resultText = "Waiting for the file to finish loading";
    else if (analysing)
        resultText = "Analysing...";
    else
    {
        const auto n = processor.smartCutSlices (range, cuts, shownMode == SampleXProcessor::SmartCutMode::transients).size();
        resultText = juce::String (n) + (n == 1 ? " slice" : " slices") + (shownRangeIsSelection ? " in the selection" : " over the whole file");

        if (shownMode == SampleXProcessor::SmartCutMode::beats)
        {
            const auto host = processor.getHostTempo();
            resultText << "  |  " << (host > 0.0 ? juce::String (host, 1) + " BPM (host)" : juce::String ("120 BPM (no host tempo)"));
        }
    }

    applyButton.setEnabled (lastComplete && ! analysing && ! range.isEmpty());
    waveform.setCutPreview (cuts, range);
    repaint();
}

void SmartCutPanel::apply()
{
    if (analysing)
        return;

    // Never apply a preview that no longer matches the controls or the selection.
    if (isTimerRunning())
    {
        stopTimer();
        analyse();
        if (analysing)
            return;
    }

    const bool transients = modeBox.getSelectedId() == 1;
    if (processor.applySmartCut (range, cuts, transients) > 0)
    {
        waveform.clearSelection();
        close();
    }
}

void SmartCutPanel::updateVisibility()
{
    const auto mode = modeBox.getSelectedId();
    sensitivity.setVisible (mode == 1);
    slices.setVisible (mode == 2);
    beatsBox.setVisible (mode == 3);
    repaint();
}

void SmartCutPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    g.setColour (theme::ledAmber);
    g.setFont (theme::heading (20.0f));
    g.drawText ("SMARTCUT", titleArea, juce::Justification::topLeft);

    g.setColour (theme::textOnDark.withAlpha (0.7f));
    g.setFont (theme::label (12.0f));
    g.drawText ("MODE", modeLabel, juce::Justification::centredLeft);

    const auto mode = modeBox.getSelectedId();
    if (mode == 1)
        g.drawText ("SENSITIVITY", sensLabel, juce::Justification::centred);
    else if (mode == 2)
        g.drawText ("SLICES", slicesLabel, juce::Justification::centred);
    else
        g.drawText ("EVERY", beatsLabel, juce::Justification::centredLeft);

    g.setColour (theme::textOnDark);
    g.setFont (theme::value (16.0f));
    g.drawFittedText (resultText, resultArea, juce::Justification::centredLeft, 2);

    g.setColour (theme::textOnDark.withAlpha (0.55f));
    g.setFont (theme::label (12.0f, false));
    g.drawFittedText ("Select a range in the waveform to cut only that part. The dashed lines show the cuts.",
                      titleArea.withTrimmedTop (28), juce::Justification::topLeft, 3);
}

void SmartCutPanel::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    titleArea = r.removeFromLeft (230);
    r.removeFromLeft (16);

    auto modeCol = r.removeFromLeft (190);
    modeLabel = modeCol.removeFromTop (20);
    modeBox.setBounds (modeCol.removeFromTop (30));
    r.removeFromLeft (24);

    auto paramCol = r.removeFromLeft (190);
    sensLabel = slicesLabel = paramCol.removeFromTop (20);
    beatsLabel = sensLabel;
    sensitivity.setBounds (paramCol.withSizeKeepingCentre (90, paramCol.getHeight()));
    slices.setBounds (sensitivity.getBounds());
    beatsBox.setBounds (paramCol.removeFromTop (30));
    r.removeFromLeft (24);

    auto buttons = r.removeFromRight (150);
    applyButton.setBounds (buttons.removeFromTop (40));
    buttons.removeFromTop (8);
    cancelButton.setBounds (buttons.removeFromTop (30));
    r.removeFromRight (24);

    resultArea = r.withSizeKeepingCentre (r.getWidth(), 50);
}

} // namespace samplex
