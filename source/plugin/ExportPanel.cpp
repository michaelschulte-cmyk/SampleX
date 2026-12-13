#include "ExportPanel.h"

#include "FlipPanel.h"
#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

ExportPanel::ExportPanel (SampleXProcessor& p, FlipPanel& f) : processor (p), flip (f)
{
    for (auto* b : { &recButton, &recordingSource, &cueSource, &exportButton, &showButton, &closeButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
    for (auto* b : { &recordingSource, &cueSource })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (0x5e7);
    }
    recordingSource.setToggleState (true, juce::dontSendNotification);
    recordingSource.setTooltip ("Export what you played: press REC, play the pads (or MIDI), press STOP.");
    cueSource.setTooltip ("Export the selected cue, rendered as it sounds and repeated as a loop.");
    recordingSource.onClick = cueSource.onClick = [this] { refresh(); };

    recButton.setTooltip ("Records everything SampleX plays. Press again to stop.");
    recButton.onClick = [this] { toggleRecording(); };
    exportButton.setColour (juce::TextButton::buttonColourId, theme::ledAmber);
    exportButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff1d1b18));
    exportButton.onClick = [this] { exportNow(); };
    showButton.onClick = [this] { if (lastExport.existsAsFile()) lastExport.revealToUser(); };
    closeButton.onClick = [this] { close(); };
    SampleXLookAndFeel::setDarkKey (recButton);
    SampleXLookAndFeel::setDarkKey (showButton);
    SampleXLookAndFeel::setDarkKey (closeButton);

    loopLength.addItemList ({ "Loop to 8 s", "Loop to 15 s", "Loop to 30 s", "Loop to 60 s" }, 1);
    loopLength.setSelectedId (1, juce::dontSendNotification);
    loopLength.setTooltip ("How long the exported cue loop is (whole repeats).");
    maxLength.addItemList ({ "Max 60 s (all plans)", "Max 2 min", "Max 8 min (Pro / Premier)" }, 1);
    maxLength.setSelectedId (1, juce::dontSendNotification);
    maxLength.setTooltip ("Suno's upload limit depends on your plan; 60 s is accepted on every plan (Suno help, 2026).");
    for (auto* c : { &loopLength, &maxLength })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
    for (auto* t : { &trimButton, &normalizeButton })
    {
        t->setToggleState (true, juce::dontSendNotification);
        t->setWantsKeyboardFocus (false);
        t->setColour (juce::ToggleButton::textColourId, theme::textOnDark);
        t->setColour (juce::ToggleButton::tickColourId, theme::ledAmber);
        addAndMakeVisible (t);
    }
    setVisible (false);
}

ExportPanel::~ExportPanel()
{
    if (processor.getRecorder().isRecording())
        processor.stopRecording();
}

void ExportPanel::open()
{
    opened = true;
    setVisible (true);
    startTimerHz (10);
    refresh();
}

void ExportPanel::close()
{
    if (! opened)
        return;
    opened = false;
    stopTimer();
    setVisible (false);
    if (onClosed)
        onClosed();
}

void ExportPanel::setSource (Source s)
{
    (s == Source::recording ? recordingSource : cueSource).setToggleState (true, juce::dontSendNotification);
    refresh();
}

void ExportPanel::toggleRecording()
{
    if (processor.getRecorder().isRecording())
    {
        processor.stopRecording();
        status = "Take recorded: " + juce::String (processor.getRecorder().secondsRecorded(), 1) + " s. Press EXPORT WAV.";
    }
    else if (processor.startRecording())
        status = "Recording... play your pads, then press STOP.";
    else
        status = "Could not create the recording file in " + SampleXProcessor::getExportFolder().getFullPathName();
    recordingSource.setToggleState (true, juce::dontSendNotification);
    refresh();
}

void ExportPanel::timerCallback()
{
    if (processor.getRecorder().isRecording())
        repaint (recInfo);
}

void ExportPanel::refresh()
{
    const bool rec = processor.getRecorder().isRecording();
    recButton.setButtonText (rec ? "STOP" : "REC");
    recButton.setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (0xffc8483a) : juce::Colour (0xff3a3632));
    const bool cueMode = cueSource.getToggleState();
    loopLength.setEnabled (cueMode);
    exportButton.setEnabled (! rec);
    showButton.setEnabled (lastExport.existsAsFile());
    repaint();
}

juce::String ExportPanel::fileNameFor (const juce::String& what) const
{
    juce::String name;
    if (const auto* slot = processor.getActiveSlot())
        name = juce::File (slot->ref.path).getFileNameWithoutExtension();
    if (name.isEmpty())
        name = "SampleX";
    name << " - " << what;
    if (const auto& a = flip.getAnalysis(); a && a->bpm > 0.0)
        name << " " << juce::roundToInt (a->bpm) << " BPM";
    if (const auto& a = flip.getAnalysis(); a && a->keyConfidence > 0.2f)
        name << " " << core::keyName (a->keyRoot, a->minor);
    return juce::File::createLegalFileName (name + " (SampleX).wav");
}

juce::File ExportPanel::exportNow()
{
    juce::AudioBuffer<float> audio;
    double rate = 48000.0;
    juce::String what;

    if (cueSource.getToggleState())
    {
        const auto* cue = processor.getCues().find (processor.getSelectedCue());
        if (cue == nullptr)
        {
            status = "Select a cue first (click a pad or a cue in the waveform).";
            repaint();
            return {};
        }
        const double seconds[] = { 8.0, 15.0, 30.0, 60.0 };
        audio = processor.bounceCue (cue->id, seconds[juce::jlimit (0, 3, loopLength.getSelectedId() - 1)], rate);
        what = cue->name.empty() ? "Cue " + juce::String (cue->id.value) : juce::String (cue->name);
    }
    else
    {
        const auto take = processor.getRecorder().getFile();
        if (! take.existsAsFile())
        {
            status = "Nothing recorded yet: press REC, play, press STOP.";
            repaint();
            return {};
        }
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (take.createInputStream().release(), true));
        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            status = "The recording could not be read.";
            repaint();
            return {};
        }
        rate = reader->sampleRate;
        const auto frames = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples, static_cast<juce::int64> (rate * 600.0)));
        audio.setSize (2, frames);
        reader->read (&audio, 0, frames, 0, true, true);
        what = "Take";
    }

    if (audio.getNumSamples() == 0)
    {
        status = "Nothing to export (the cue is silent or still loading).";
        repaint();
        return {};
    }

    std::vector<std::vector<float>> ch (2);
    for (int c = 0; c < 2; ++c)
        ch[static_cast<size_t> (c)].assign (audio.getReadPointer (juce::jmin (c, audio.getNumChannels() - 1)),
                                            audio.getReadPointer (juce::jmin (c, audio.getNumChannels() - 1)) + audio.getNumSamples());

    core::ExportOptions o;
    o.sampleRate = rate;
    o.trimSilence = trimButton.getToggleState();
    o.normalize = normalizeButton.getToggleState();
    const double maxSeconds[] = { 60.0, 120.0, 480.0 };
    o.maxSeconds = maxSeconds[juce::jlimit (0, 2, maxLength.getSelectedId() - 1)];
    const auto report = core::prepareExport (ch, o);
    if (report.silent)
    {
        status = "The audio is silent: nothing exported.";
        repaint();
        return {};
    }

    const auto file = SampleXProcessor::getExportFolder().getChildFile (fileNameFor (what)).getNonexistentSibling();
    file.getParentDirectory().createDirectory();
    {
        juce::AudioBuffer<float> out (2, static_cast<int> (ch[0].size()));
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, 0, ch[static_cast<size_t> (c)].data(), out.getNumSamples());

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples()))
        {
            status = "Could not write " + file.getFullPathName();
            repaint();
            return {};
        }
    }

    lastExport = file;
    status = "Saved " + file.getFileName() + "  (" + juce::String (report.seconds, 1) + " s, "
           + juce::String (rate / 1000.0, 1) + " kHz, 24-bit"
           + (report.looped ? ", repeated " + juce::String (report.repeats) + "x to reach 6 s" : juce::String())
           + (report.cut ? ", cut at the limit" : "") + ")";
    refresh();
    return file;
}

void ExportPanel::mouseDown (const juce::MouseEvent&) {}

void ExportPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (dragTile.contains (e.getMouseDownPosition()) && lastExport.existsAsFile() && e.getDistanceFromDragStart() > 4)
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ lastExport.getFullPathName() }, false, this);
}

void ExportPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    g.setColour (theme::ledAmber);
    g.setFont (theme::label (17.0f));
    g.drawText ("EXPORT FOR SUNO", titleArea, juce::Justification::centredLeft);

    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (12.5f, false));
    g.drawFittedText ("1  Flip or chop your sample   2  REC and play the pads (or pick a cue)   3  EXPORT WAV   "
                      "4  In Suno: Create > Upload Audio, or drag the file there.\n"
                      "Only upload audio you made or are allowed to use.", textArea, juce::Justification::topLeft, 3);

    auto r = recInfo;
    g.setFont (theme::value (13.0f));
    if (processor.getRecorder().isRecording())
    {
        g.setColour (juce::Colour (0xffe0604e));
        g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8f REC ") + juce::String (processor.getRecorder().secondsRecorded(), 1) + " s", r, juce::Justification::centredLeft);
    }
    else if (processor.getRecorder().getFile().existsAsFile())
    {
        g.setColour (theme::textOnDark);
        g.drawText ("Take: " + juce::String (processor.getRecorder().secondsRecorded(), 1) + " s", r, juce::Justification::centredLeft);
    }

    // Drag tile for the last export.
    const bool ready = lastExport.existsAsFile();
    g.setColour (ready ? theme::ledAmber.withAlpha (0.18f) : theme::panelLine.withAlpha (0.3f));
    g.fillRoundedRectangle (dragTile.toFloat(), 5.0f);
    g.setColour (ready ? theme::ledAmber : theme::textOnDarkMuted);
    const float dash[] = { 4.0f, 3.0f };
    juce::Path border;
    border.addRoundedRectangle (dragTile.toFloat().reduced (1.0f), 5.0f);
    juce::PathStrokeType (1.2f).createDashedStroke (border, border, dash, 2);
    g.fillPath (border);
    g.setFont (theme::label (13.0f));
    g.drawFittedText (ready ? "DRAG THE FILE\nTO SUNO OR YOUR DAW" : "EXPORT FIRST,\nTHEN DRAG FROM HERE", dragTile.reduced (6), juce::Justification::centred, 2);

    g.setColour (status.startsWith ("Saved") ? theme::ledSage : theme::textOnDark);
    g.setFont (theme::label (12.5f, false));
    g.drawFittedText (status, getLocalBounds().reduced (14, 8).removeFromBottom (18), juce::Justification::centredLeft, 1);
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 8);
    r.removeFromBottom (20);
    auto left = r.removeFromLeft (330);
    titleArea = left.removeFromTop (24);
    textArea = left.withTrimmedTop (4);

    r.removeFromLeft (16);
    dragTile = r.removeFromRight (170).withTrimmedBottom (4);
    r.removeFromRight (16);

    auto row1 = r.removeFromTop (30);
    recButton.setBounds (row1.removeFromLeft (72));
    row1.removeFromLeft (8);
    recInfo = row1.removeFromLeft (120);
    row1.removeFromLeft (8);
    closeButton.setBounds (row1.removeFromRight (64));

    r.removeFromTop (8);
    auto row2 = r.removeFromTop (28);
    recordingSource.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (4);
    cueSource.setBounds (row2.removeFromLeft (170));
    row2.removeFromLeft (8);
    loopLength.setBounds (row2);

    r.removeFromTop (8);
    auto row3 = r.removeFromTop (28);
    maxLength.setBounds (row3.removeFromLeft (180));
    row3.removeFromLeft (8);
    trimButton.setBounds (row3.removeFromLeft (110));
    normalizeButton.setBounds (row3);

    r.removeFromTop (8);
    auto row4 = r.removeFromTop (30);
    exportButton.setBounds (row4.removeFromLeft (140));
    row4.removeFromLeft (8);
    showButton.setBounds (row4.removeFromLeft (100));
}

} // namespace samplex
