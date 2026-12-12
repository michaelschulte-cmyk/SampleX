#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    /** App-wide preferences (edition, scale), shared by all SampleX windows on this computer. */
    juce::PropertiesFile& preferences()
    {
        static std::unique_ptr<juce::PropertiesFile> file = []
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "SampleX";
            o.folderName = "MZO Beatz" + juce::String (juce::File::getSeparatorString()) + "SampleX";
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            return std::make_unique<juce::PropertiesFile> (o);
        }();
        return *file;
    }

    void darkKey (juce::Button& b) { SampleXLookAndFeel::setDarkKey (b); }

    constexpr float scaleSteps[] = { 0.75f, 0.9f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
}

SampleXEditor::SampleXEditor (SampleXProcessor& p)
    : AudioProcessorEditor (p), processor (p), waveform (p), cuePanel (p), smartCutPanel (p, waveform), heritagePanel (p), pads (p)
{
    theme::apply (preferences().getIntValue ("edition", 0) == 1 ? theme::Edition::midnight : theme::Edition::heritage);
    lookAndFeel.refreshColours();
    setLookAndFeel (&lookAndFeel);
    tooltips.setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (content);
    content.addAndMakeVisible (waveform);
    content.addAndMakeVisible (cuePanel);
    content.addChildComponent (smartCutPanel);
    content.addChildComponent (heritagePanel);
    content.addAndMakeVisible (pads);

    for (auto* b : { &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton, &deleteButton,
                     &lockButton, &undoButton, &redoButton, &chopButton, &smartCutButton, &heritageToolButton, &heritageButton, &midnightButton })
    {
        b->setWantsKeyboardFocus (false);
        content.addAndMakeVisible (*b);
    }

    for (auto* b : { &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton, &deleteButton,
                     &lockButton, &undoButton, &redoButton, &chopButton, &smartCutButton, &heritageToolButton })
        darkKey (*b);

    loadButton.onClick = [this] { openFileChooser (false); };
    relinkButton.onClick = [this] { openFileChooser (true); };
    addCueButton.onClick = [this] { addCueFromSelection(); };
    deleteButton.onClick = [this] { processor.deleteCue (processor.getSelectedCue()); };
    lockButton.onClick = [this] { processor.toggleCueLock (processor.getSelectedCue()); };
    undoButton.onClick = [this] { processor.undo(); };
    redoButton.onClick = [this] { processor.redo(); };

    auto stepSource = [this] (int dir)
    {
        const auto& slots = processor.getSources().slots();
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i]->ref.id == processor.getActiveSourceId())
            {
                const auto next = static_cast<int> (i) + dir;
                if (next >= 0 && next < static_cast<int> (slots.size()))
                    processor.setActiveSource (slots[static_cast<size_t> (next)]->ref.id);
                return;
            }
    };
    prevSourceButton.onClick = [stepSource] { stepSource (-1); };
    nextSourceButton.onClick = [stepSource] { stepSource (1); };
    prevSourceButton.setTooltip ("Previous source");
    nextSourceButton.setTooltip ("Next source");

    chopButton.setTooltip ("Plays the file; every key or pad you press starts a new cue there. Press again to stop.");
    chopButton.onClick = [this]
    {
        if (processor.isLiveChopping())
            processor.stopLiveChop();
        else
            processor.startLiveChop();
    };

    smartCutButton.setTooltip ("Cut the file (or the selection) at its hits, into equal slices or on the beat grid.");
    smartCutButton.setClickingTogglesState (false);
    smartCutButton.onClick = [this] { toggleSmartCut(); };
    smartCutPanel.onClosed = [this]
    {
        cuePanel.setVisible (true);
        smartCutButton.setToggleState (false, juce::dontSendNotification);
    };

    heritageToolButton.setTooltip ("Vintage machine character for the selected cue (inspired by classic samplers).");
    heritageToolButton.onClick = [this] { toggleHeritage(); };
    heritagePanel.onClosed = [this]
    {
        cuePanel.setVisible (! smartCutPanel.isOpen());
        heritageToolButton.setToggleState (false, juce::dontSendNotification);
    };

    heritageButton.setTooltip ("Heritage edition (ivory)");
    midnightButton.setTooltip ("Midnight edition (dark)");
    heritageButton.onClick = [this] { setEdition (theme::Edition::heritage); };
    midnightButton.onClick = [this] { setEdition (theme::Edition::midnight); };

    keyModeBox.addItemList ({ "Keys: Slice", "Keys: Chromatic", "Keys: Hybrid" }, 1);
    keyModeBox.setTooltip ("Slice: each key plays its cue. Chromatic: all keys play the chromatic cue, transposed. "
                           "Hybrid: mapped keys play their cue, the others the chromatic cue.");
    keyModeBox.onChange = [this] { processor.setKeyMode (static_cast<core::KeyMode> (keyModeBox.getSelectedId() - 1)); };

    for (int i = 0; i < 7; ++i)
        scaleBox.addItem (juce::String (juce::roundToInt (scaleSteps[i] * 100.0f)) + " %", i + 1);
    scaleBox.setTooltip ("Window size");
    scaleBox.onChange = [this]
    {
        if (const auto id = scaleBox.getSelectedId(); id > 0)
            setUiScale (scaleSteps[id - 1]);
    };

    sourceBox.setTextWhenNothingSelected ("No source");
    sourceBox.onChange = [this]
    {
        if (const auto id = sourceBox.getSelectedId(); id > 0)
            processor.setActiveSource (core::AssetId { static_cast<std::uint64_t> (id) });
    };

    for (auto* c : { &keyModeBox, &scaleBox, &sourceBox })
    {
        c->setWantsKeyboardFocus (false);
        content.addAndMakeVisible (*c);
    }

    layerButton.setTooltip ("Off: mapping a key that is already used moves it to the new cue. On: both cues play together.");
    layerButton.setWantsKeyboardFocus (false);
    content.addAndMakeVisible (layerButton);

    const char* bankNames[] = { "A", "B", "C", "D" };
    for (int b = 0; b < 4; ++b)
    {
        bankButtons[b].setButtonText (bankNames[b]);
        bankButtons[b].setWantsKeyboardFocus (false);
        bankButtons[b].setTooltip ("Bank " + juce::String (bankNames[b]) + ": notes " + juce::String (36 + b * 16) + "-" + juce::String (51 + b * 16));
        bankButtons[b].onClick = [this, b] { pads.setBank (b); };
        content.addAndMakeVisible (bankButtons[b]);
    }
    pads.onBankChanged = [this] (int bank)
    {
        for (int b = 0; b < 4; ++b)
            bankButtons[b].setToggleState (b == bank, juce::dontSendNotification);
    };
    pads.setBank (0);
    pads.setKeys (PadGrid::keysFromString (preferences().getValue ("padKeys", PadGrid::keysToString (PadGrid::defaultKeys()))));
    pads.onKeysChanged = [this]
    {
        preferences().setValue ("padKeys", PadGrid::keysToString (pads.getKeys()));
        preferences().saveIfNeeded();
    };

    outputKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    outputKnob.setColour (juce::Slider::textBoxTextColourId, theme::textGraphite);
    outputKnob.setWantsKeyboardFocus (false);
    outputAttachment = std::make_unique<juce::SliderParameterAttachment> (*processor.outputGain, outputKnob);
    outputKnob.setTextValueSuffix (" dB");
    content.addAndMakeVisible (outputKnob);

    // Global pitch: the whole instrument, so all pads stay equally fast.
    for (auto* k : { &globalPitchKnob, &globalFineKnob })
    {
        k->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 16);
        k->setColour (juce::Slider::textBoxTextColourId, theme::textGraphite);
        k->setWantsKeyboardFocus (false);
        content.addAndMakeVisible (*k);
    }
    pitchAttachment = std::make_unique<juce::SliderParameterAttachment> (*processor.globalPitch, globalPitchKnob);
    fineAttachment = std::make_unique<juce::SliderParameterAttachment> (*processor.globalFine, globalFineKnob);
    globalPitchKnob.setTextValueSuffix (" st");
    globalFineKnob.setTextValueSuffix (" ct");
    globalPitchKnob.setDoubleClickReturnValue (true, 0.0);
    globalFineKnob.setDoubleClickReturnValue (true, 0.0);
    globalPitchKnob.setTooltip ("Global pitch for all pads and cues (automatable). Tape cues change speed together, "
                                "elastic and sync cues change pitch only. Double-click: 0.");
    globalFineKnob.setTooltip ("Global fine tune in cents (automatable). Double-click: 0.");
    pads.setTooltip ("Pad 1 = note 36 (bank A). Computer keys play the pads; right-click a pad to change its key. "
                     "Drag a selection or cue onto a pad to map it.");

    setWantsKeyboardFocus (true);
    lastInfo = describeSource();
    addCueButton.setEnabled (false);

    // Fixed aspect ratio: the design is scaled as a whole.
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (static_cast<double> (baseWidth) / baseHeight);
    setResizeLimits (juce::roundToInt (baseWidth * 0.75f), juce::roundToInt (baseHeight * 0.75f), baseWidth * 2, baseHeight * 2);
    content.setBounds (0, 0, baseWidth, baseHeight);
    layoutContent();

    const auto scale = static_cast<float> (preferences().getDoubleValue ("uiScale", 1.0));
    setSize (juce::roundToInt (baseWidth * juce::jlimit (0.75f, 2.0f, scale)), juce::roundToInt (baseHeight * juce::jlimit (0.75f, 2.0f, scale)));
    sendLookAndFeelChange(); // children created before the look-and-feel was set pick it up now
    refreshControls();
    startTimerHz (30);
}

SampleXEditor::~SampleXEditor()
{
    if (auditionNote >= 0)
        processor.padReleased (auditionNote);

    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void SampleXEditor::setEdition (theme::Edition e)
{
    theme::apply (e);
    preferences().setValue ("edition", e == theme::Edition::midnight ? 1 : 0);
    preferences().saveIfNeeded();
    lookAndFeel.refreshColours();
    outputKnob.setColour (juce::Slider::textBoxTextColourId, theme::textGraphite);
    sendLookAndFeelChange();
    refreshControls();
    repaint();
}

void SampleXEditor::setUiScale (float scale)
{
    scale = juce::jlimit (0.75f, 2.0f, scale);
    preferences().setValue ("uiScale", static_cast<double> (scale));
    preferences().saveIfNeeded();
    setSize (juce::roundToInt (baseWidth * scale), juce::roundToInt (baseHeight * scale));
}

void SampleXEditor::resized()
{
    const float scale = static_cast<float> (getWidth()) / static_cast<float> (baseWidth);
    content.setTransform (juce::AffineTransform::scale (scale));

    int best = 1;
    for (int i = 0; i < 7; ++i)
        if (std::abs (scaleSteps[i] - scale) < std::abs (scaleSteps[best - 1] - scale))
            best = i + 1;
    scaleBox.setSelectedId (std::abs (scaleSteps[best - 1] - scale) < 0.02f ? best : 0, juce::dontSendNotification);
    if (scaleBox.getSelectedId() == 0)
        scaleBox.setText (juce::String (juce::roundToInt (scale * 100.0f)) + " %", juce::dontSendNotification);
}

void SampleXEditor::layoutContent()
{
    auto area = juce::Rectangle<int> (0, 0, baseWidth, baseHeight).reduced (16);

    // Header.
    headerArea = area.removeFromTop (72);
    {
        auto h = headerArea;
        auto right = h.removeFromRight (276).withSizeKeepingCentre (276, 64);
        auto row1 = right.removeFromTop (30);
        heritageButton.setBounds (row1.removeFromLeft (136));
        row1.removeFromLeft (4);
        midnightButton.setBounds (row1);
        right.removeFromTop (4);
        scaleBox.setBounds (right.removeFromRight (136));

        h.removeFromRight (20);
        statusArea = h.removeFromRight (520).withSizeKeepingCentre (520, 64);
        auto s = statusArea.reduced (10, 6);
        auto top = s.removeFromTop (26);
        loadButton.setBounds (top.removeFromRight (62));
        top.removeFromRight (6);
        nextSourceButton.setBounds (top.removeFromRight (26));
        top.removeFromRight (2);
        prevSourceButton.setBounds (top.removeFromRight (26));
        top.removeFromRight (6);
        top.removeFromLeft (64);
        sourceBox.setBounds (top);
    }

    area.removeFromTop (10);

    // Performance zone at the bottom.
    perfArea = area.removeFromBottom (226);
    area.removeFromBottom (12);

    // Dark waveform panel with toolbar, waveform and parameter strip.
    wavePanel = area;
    {
        auto w = wavePanel.reduced (12, 10);
        toolbarArea = w.removeFromTop (30);
        auto t = toolbarArea;

        for (auto* b : { &addCueButton, &deleteButton, &lockButton })
        {
            b->setBounds (t.removeFromLeft (86));
            t.removeFromLeft (6);
        }
        t.removeFromLeft (8);
        for (auto* b : { &undoButton, &redoButton })
        {
            b->setBounds (t.removeFromLeft (70));
            t.removeFromLeft (6);
        }
        t.removeFromLeft (8);
        chopButton.setBounds (t.removeFromLeft (110));
        t.removeFromLeft (6);
        smartCutButton.setBounds (t.removeFromLeft (100));
        t.removeFromLeft (6);
        heritageToolButton.setBounds (t.removeFromLeft (100));

        relinkButton.setBounds (t.removeFromRight (96));
        t.removeFromRight (12);
        layerButton.setBounds (t.removeFromRight (150));
        t.removeFromRight (8);
        keyModeBox.setBounds (t.removeFromRight (150));

        w.removeFromTop (6);
        infoArea = w.removeFromTop (18);
        w.removeFromTop (4);
        stripArea = w.removeFromBottom (136);
        w.removeFromBottom (8);
        waveform.setBounds (w);
        cuePanel.setBounds (stripArea);
        smartCutPanel.setBounds (stripArea);
        heritagePanel.setBounds (stripArea);
    }

    // Performance zone: banks | pads | output.
    {
        auto p = perfArea.reduced (14, 12);
        bankArea = p.removeFromLeft (190);
        p.removeFromLeft (16);
        outputArea = p.removeFromRight (220);
        p.removeFromRight (16);
        padArea = p;
        pads.setBounds (padArea);

        auto b = bankArea;
        b.removeFromTop (26);
        auto row = b.removeFromTop (34);
        const int w = row.getWidth() / 4;
        for (auto& button : bankButtons)
            button.setBounds (row.removeFromLeft (w).reduced (3, 0));

        b.removeFromTop (12);
        globalArea = b;
        b.removeFromTop (22);
        const int kw = b.getWidth() / 2;
        globalPitchKnob.setBounds (b.removeFromLeft (kw).withSizeKeepingCentre (86, juce::jmin (b.getHeight(), 116)));
        globalFineKnob.setBounds (b.withSizeKeepingCentre (86, juce::jmin (b.getHeight(), 116)));

        auto o = outputArea;
        meterArea = o.removeFromRight (54).reduced (8, 22);
        o.removeFromTop (22);
        outputKnob.setBounds (o.removeFromTop (124).withSizeKeepingCentre (110, 124));
    }
}

//==============================================================================
void SampleXEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::chassisIvory);
}

void SampleXEditor::drawWordmark (juce::Graphics& g, juce::Rectangle<float> area)
{
    // "SAMPLE" + a geometric copper X drawn as outlined strokes (own design, no font glyph).
    const float h = 40.0f;
    g.setColour (theme::textGraphite);
    g.setFont (theme::heading (h * 1.25f));
    const float textW = juce::GlyphArrangement::getStringWidth (theme::heading (h * 1.25f), "SAMPLE");
    g.drawText ("SAMPLE", area.withWidth (textW + 4.0f).withHeight (h + 8.0f), juce::Justification::centredLeft);

    const auto x = juce::Rectangle<float> (area.getX() + textW + 10.0f, area.getY() + 6.0f, h * 0.95f, h * 0.95f);
    juce::Path p;
    const float gap = 4.0f;
    p.startNewSubPath (x.getX(), x.getY());
    p.lineTo (x.getRight() - gap, x.getBottom());
    p.startNewSubPath (x.getX() + gap, x.getY());
    p.lineTo (x.getRight(), x.getBottom());
    p.startNewSubPath (x.getRight() - gap, x.getY());
    p.lineTo (x.getX(), x.getBottom());
    p.startNewSubPath (x.getRight(), x.getY());
    p.lineTo (x.getX() + gap, x.getBottom());
    g.setColour (theme::brandCopper);
    g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));

    g.setColour (theme::textGraphite);
    g.setFont (theme::label (17.0f));
    g.drawText ("BY MZO BEATZ", juce::Rectangle<float> (area.getX() + 2.0f, area.getY() + h + 6.0f, 200.0f, 18.0f), juce::Justification::centredLeft);
}

void SampleXEditor::drawStatusDisplay (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto f = r.toFloat();
    g.setColour (theme::chassisEdge.darker (0.3f));
    g.fillRoundedRectangle (f.expanded (3.0f), 7.0f);
    g.setColour (theme::displayLcd);
    g.fillRoundedRectangle (f, 5.0f);

    auto s = r.reduced (10, 6);
    auto top = s.removeFromTop (26);
    g.setFont (theme::label (14.0f));
    g.setColour (theme::textOnDarkMuted);
    g.drawText ("SOURCE:", top.removeFromLeft (64), juce::Justification::centredLeft);

    s.removeFromTop (6);
    // Only measured values; nothing is estimated or invented (docs/DESIGN_SYSTEM.md, deviation 7).
    const auto mb = static_cast<double> (processor.getSampleMemoryBytes()) / (1024.0 * 1024.0);
    const juce::StringArray items {
        "CPU: " + juce::String (processor.getCpuLoad() * 100.0f, 1) + "%",
        "SAMPLES: " + juce::String (mb, mb < 10.0 ? 1 : 0) + " MB",
        "VOICES: " + juce::String (processor.getSoundingVoices()) + " / 128",
        "RATE: " + juce::String (processor.getSampleRate() > 0.0 ? processor.getSampleRate() / 1000.0 : 0.0, 1) + " kHz"
    };
    const int w = s.getWidth() / items.size();
    g.setFont (theme::label (14.0f));

    for (const auto& item : items)
    {
        auto cell = s.removeFromLeft (w);
        const auto name = item.upToFirstOccurrenceOf (":", true, false);
        g.setColour (theme::textOnDarkMuted);
        const int nameW = juce::GlyphArrangement::getStringWidthInt (theme::label (14.0f), name + " ");
        g.drawText (name, cell.removeFromLeft (nameW), juce::Justification::centredLeft);
        g.setColour (theme::textOnDark);
        g.drawText (item.fromFirstOccurrenceOf (": ", false, false), cell, juce::Justification::centredLeft);
    }
}

void SampleXEditor::drawMeter (juce::Graphics& g, juce::Rectangle<int> r, float level, float peakHold)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (r.toFloat(), 3.0f);
    auto inner = r.reduced (3);
    const int segments = 20;
    const float segH = static_cast<float> (inner.getHeight()) / segments;
    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const float holdDb = juce::Decibels::gainToDecibels (peakHold, -60.0f);

    for (int i = 0; i < segments; ++i)
    {
        const float segDb = -60.0f + 63.0f * static_cast<float> (i + 1) / segments; // top segment = +3 dB
        const auto seg = juce::Rectangle<float> (static_cast<float> (inner.getX()), static_cast<float> (inner.getBottom()) - (i + 1) * segH,
                                                 static_cast<float> (inner.getWidth()), segH).reduced (0.0f, 1.0f);
        const auto colour = segDb > 0.0f ? theme::cueRust : segDb > -9.0f ? theme::meterAmber : theme::meterGreen;
        const bool lit = db >= segDb - 63.0f / segments || (holdDb >= segDb - 63.0f / segments && holdDb < segDb);
        g.setColour (lit ? colour : colour.withAlpha (0.13f));
        g.fillRect (seg);
    }
}

void SampleXEditor::paintContent (juce::Graphics& g)
{
    const auto bounds = content.getLocalBounds().toFloat();
    g.setColour (theme::chassisIvory);
    g.fillRect (bounds);

    // Header.
    drawWordmark (g, headerArea.toFloat().withTrimmedLeft (8.0f));
    drawStatusDisplay (g, statusArea);

    // Waveform panel (dark, inset).
    const auto wp = wavePanel.toFloat();
    g.setColour (theme::chassisEdge.darker (0.35f));
    g.fillRoundedRectangle (wp.expanded (3.0f), 9.0f);
    g.setColour (theme::panelGraphite);
    g.fillRoundedRectangle (wp, 7.0f);
    g.setColour (theme::panelLine);
    g.drawHorizontalLine (stripArea.getY() - 4, static_cast<float> (wavePanel.getX() + 10), static_cast<float> (wavePanel.getRight() - 10));

    g.setColour (theme::textOnDarkMuted);
    g.setFont (theme::label (14.0f, false));
    g.drawText (lastInfo, infoArea, juce::Justification::centredLeft);

    // Performance zone.
    g.setColour (theme::chassisEdge);
    g.drawHorizontalLine (perfArea.getY() - 6, static_cast<float> (perfArea.getX()), static_cast<float> (perfArea.getRight()));

    g.setColour (theme::textGraphite);
    g.setFont (theme::label (17.0f));
    auto bankTitle = bankArea.withHeight (22);
    g.drawText ("BANK", bankTitle, juce::Justification::centred);
    g.setColour (theme::chassisEdge.darker (0.2f));
    g.drawHorizontalLine (bankTitle.getCentreY(), static_cast<float> (bankTitle.getX()), static_cast<float> (bankTitle.getCentreX() - 30));
    g.drawHorizontalLine (bankTitle.getCentreY(), static_cast<float> (bankTitle.getCentreX() + 30), static_cast<float> (bankTitle.getRight()));

    // Global pitch section under the bank buttons.
    {
        auto title = globalArea.withHeight (20);
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (14.0f));
        g.drawText ("GLOBAL PITCH", title.removeFromLeft (title.getWidth() / 2), juce::Justification::centred);
        g.drawText ("FINE", title, juce::Justification::centred);
    }

    // Output.
    g.setColour (theme::textGraphite);
    g.setFont (theme::label (17.0f));
    g.drawText ("OUTPUT", outputArea.withWidth (outputArea.getWidth() - 54).withHeight (20), juce::Justification::centred);
    g.setFont (theme::label (12.0f, false));
    g.setColour (theme::textMuted);
    g.drawText ("L  R", meterArea.withY (meterArea.getBottom() + 2).withHeight (14), juce::Justification::centred);

    auto m = meterArea;
    drawMeter (g, m.removeFromLeft (m.getWidth() / 2 - 2), meterL, holdL);
    m.removeFromLeft (4);
    drawMeter (g, m, meterR, holdR);
}

//==============================================================================
bool SampleXEditor::keyPressed (const juce::KeyPress& key)
{
    const auto cmd = key.getModifiers().isCommandDown();
    const auto shift = key.getModifiers().isShiftDown();
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (cmd && (key.getKeyCode() == 'Z' || ch == 'z'))
        return shift ? processor.redo() : processor.undo();

    if (cmd && (key.getKeyCode() == 'Y' || ch == 'y'))
        return processor.redo();

    // Pads on the computer keyboard (and key assignment) come first, after Cmd shortcuts.
    if (pads.handleKeyPress (key))
        return true;

    if (key == juce::KeyPress::escapeKey && heritagePanel.isOpen())
    {
        heritagePanel.close();
        return true;
    }

    if (key == juce::KeyPress::escapeKey && smartCutPanel.isOpen())
    {
        smartCutPanel.close();
        return true;
    }

    if (! cmd && key == juce::KeyPress::returnKey)
    {
        if (smartCutPanel.isOpen() && key == juce::KeyPress::returnKey)
        {
            smartCutPanel.applyNow();
            return true;
        }
        addCueFromSelection();
        return true;
    }

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        return processor.deleteCue (processor.getSelectedCue());

    if (! cmd && ch == 'l')
        return processor.toggleCueLock (processor.getSelectedCue());

    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        selectNeighbourCue (key == juce::KeyPress::leftKey ? -1 : 1);
        return true;
    }

    if (key == juce::KeyPress::spaceKey)
    {
        if (const auto* cue = processor.getCues().find (processor.getSelectedCue()); cue != nullptr && auditionNote < 0 && cue->playback.midiNote >= 0)
        {
            auditionNote = cue->playback.midiNote;
            processor.padPressed (auditionNote, 0.8f);
        }
        return true;
    }

    return false;
}

bool SampleXEditor::keyStateChanged (bool)
{
    pads.releaseLiftedKeys();

    if (auditionNote >= 0 && ! juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey))
    {
        processor.padReleased (auditionNote);
        auditionNote = -1;
    }

    return false;
}

void SampleXEditor::selectNeighbourCue (int direction)
{
    std::vector<const core::Cue*> list;
    for (const auto& c : processor.getCues().cues())
        if (c.source == processor.getActiveSourceId())
            list.push_back (&c);

    if (list.empty())
        return;

    std::sort (list.begin(), list.end(), [] (const core::Cue* a, const core::Cue* b)
    {
        return a->range.start != b->range.start ? a->range.start < b->range.start : a->id.value < b->id.value;
    });

    int index = -1;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i]->id == processor.getSelectedCue())
            index = static_cast<int> (i);

    index = index < 0 ? (direction > 0 ? 0 : static_cast<int> (list.size()) - 1)
                      : juce::jlimit (0, static_cast<int> (list.size()) - 1, index + direction);
    processor.selectCue (list[static_cast<size_t> (index)]->id);
}

void SampleXEditor::toggleSmartCut()
{
    if (smartCutPanel.isOpen())
    {
        smartCutPanel.close();
        return;
    }

    heritagePanel.close();
    cuePanel.setVisible (false);
    smartCutButton.setToggleState (true, juce::dontSendNotification);
    smartCutPanel.open();
}

juce::Array<juce::File> SampleXEditor::audioFilesIn (const juce::StringArray& items) const
{
    juce::Array<juce::File> files;

    for (auto item : items)
    {
        item = item.trim();
        if (item.isEmpty())
            continue;

        juce::File f;
        if (item.startsWithIgnoreCase ("file:"))
            f = juce::URL (item).getLocalFile();
        else if (juce::File::isAbsolutePath (item))
            f = juce::File (item);

        if (f.existsAsFile() && processor.getLoader().isSupportedFile (f))
            files.add (f);
    }

    return files;
}

bool SampleXEditor::isInterestedInFileDrag (const juce::StringArray& files) { return ! audioFilesIn (files).isEmpty(); }

void SampleXEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (const auto& f : audioFilesIn (files))
        processor.loadFile (f);
}

bool SampleXEditor::isInterestedInTextDrag (const juce::String& text)
{
    return ! audioFilesIn (juce::StringArray::fromLines (text)).isEmpty();
}

void SampleXEditor::textDropped (const juce::String& text, int x, int y)
{
    filesDropped (juce::StringArray::fromLines (text), x, y);
}

void SampleXEditor::toggleHeritage()
{
    if (heritagePanel.isOpen())
    {
        heritagePanel.close();
        return;
    }

    smartCutPanel.close();
    cuePanel.setVisible (false);
    heritageToolButton.setToggleState (true, juce::dontSendNotification);
    heritagePanel.open();
}

void SampleXEditor::addCueFromSelection()
{
    if (const auto sel = waveform.getSelection())
        if (processor.addCue (*sel))
            waveform.clearSelection();
}

void SampleXEditor::timerCallback()
{
    if (processor.getRevision() != lastRevision)
        refreshControls();

    const auto info = describeSource();

    if (info != lastInfo)
    {
        lastInfo = info;
        content.repaint (infoArea);
    }

    addCueButton.setEnabled (waveform.getSelection().has_value());
    smartCutPanel.poll();
    pads.releaseLiftedKeys(); // also catches keys released while the window lost focus
    pads.updateLights();

    // Meters: fast attack, ~20 dB/s fall, 1 s peak hold decay.
    const auto [l, r] = processor.takeOutputPeaks();
    const float fall = std::pow (10.0f, -20.0f / 20.0f / 30.0f);
    meterL = juce::jmax (l, meterL * fall);
    meterR = juce::jmax (r, meterR * fall);
    holdL = juce::jmax (l, holdL * 0.985f);
    holdR = juce::jmax (r, holdR * 0.985f);
    content.repaint (meterArea.expanded (2));
    content.repaint (statusArea.withTrimmedTop (36));
}

void SampleXEditor::refreshControls()
{
    lastRevision = processor.getRevision();
    cuePanel.refresh();
    heritagePanel.refresh();
    pads.refresh();
    keyModeBox.setSelectedId (static_cast<int> (processor.getKeyMode()) + 1, juce::dontSendNotification);
    layerButton.setToggleState (processor.getLayerOnCollision(), juce::dontSendNotification);
    chopButton.setToggleState (processor.isLiveChopping(), juce::dontSendNotification);
    chopButton.setButtonText (processor.isLiveChopping() ? "Stop Chop (" + juce::String (processor.getNumChopMarks()) + ")" : "Live Chop");
    heritageButton.setToggleState (theme::current() == theme::Edition::heritage, juce::dontSendNotification);
    midnightButton.setToggleState (theme::current() == theme::Edition::midnight, juce::dontSendNotification);
    layerButton.setColour (juce::ToggleButton::textColourId, theme::textOnDark);

    sourceBox.clear (juce::dontSendNotification);

    for (const auto& slot : processor.getSources().slots())
    {
        auto name = juce::File (slot->ref.path).getFileName();

        if (slot->status == SourceManager::Status::missing || slot->status == SourceManager::Status::failed)
            name << "  (missing)";

        sourceBox.addItem (name, static_cast<int> (slot->ref.id.value));
    }

    sourceBox.setSelectedId (static_cast<int> (processor.getActiveSourceId().value), juce::dontSendNotification);
    const auto numSources = processor.getSources().slots().size();
    prevSourceButton.setEnabled (numSources > 1);
    nextSourceButton.setEnabled (numSources > 1);

    const auto* slot = processor.getActiveSlot();
    relinkButton.setVisible (slot != nullptr
                             && (slot->status == SourceManager::Status::missing || slot->status == SourceManager::Status::failed));

    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    deleteButton.setEnabled (cue != nullptr && ! cue->locked);
    lockButton.setEnabled (cue != nullptr);
    lockButton.setButtonText (cue != nullptr && cue->locked ? "Unlock" : "Lock");
    undoButton.setEnabled (processor.canUndo());
    redoButton.setEnabled (processor.canRedo());
    content.repaint();
}

juce::String SampleXEditor::describeSource() const
{
    const auto* slot = processor.getActiveSlot();

    if (slot == nullptr)
        return "Drop audio files onto the waveform or press Load. Supported: WAV, AIFF, FLAC, OGG, MP3.";

    if (slot->asset == nullptr)
        return juce::File (slot->ref.path).getFileName();

    const auto& asset = *slot->asset;
    const double seconds = static_cast<double> (asset.lengthInFrames()) / asset.sampleRate();
    juce::String info = juce::File (asset.sourcePath()).getFileName()
                      + "   |   " + juce::String (asset.sampleRate() / 1000.0, 1) + " kHz"
                      + "   |   " + (asset.numChannels() == 1 ? "Mono" : "Stereo")
                      + "   |   " + juce::String (seconds, 2) + " s";

    if (processor.getLearnTarget().isValid())
        info << "   |   Learn: press a key or pad for cue " << juce::String (processor.getLearnTarget().value);
    else if (processor.isLiveChopping())
        info << "   |   Live Chop: press keys or pads to set cue starts";
    else if (const auto* cue = processor.getCues().find (processor.getSelectedCue()))
        info << "   |   Cue " << juce::String (cue->id.value) << ": " << juce::String (cue->range.start)
             << " - " << juce::String (cue->range.end) << " samples"
             << " (" << juce::String (static_cast<double> (cue->range.length()) / asset.sampleRate() * 1000.0, 1) << " ms)"
             << (cue->playback.midiNote >= 0 ? "   |   Note " + CuePanel::noteName (cue->playback.midiNote) : juce::String ("   |   No note"));
    else
        info << "   |   Drag to select, then Add Cue (Enter). New cues are mapped from C1 (36) upwards.";

    return info;
}

void SampleXEditor::openFileChooser (bool relink)
{
    chooser = std::make_unique<juce::FileChooser> (relink ? "Find the missing audio file" : "Load audio",
                                                   juce::File(), processor.getLoader().getSupportedWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, relink] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (! file.existsAsFile())
                                  return;

                              if (relink)
                                  processor.relinkActiveSource (file);
                              else
                                  processor.loadFile (file);
                          });
}

} // namespace samplex
