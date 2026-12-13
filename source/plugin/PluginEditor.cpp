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

    constexpr float scaleSteps[] = { 0.65f, 0.75f, 0.85f, 1.0f, 1.25f, 1.5f, 2.0f };
}

SampleXEditor::SampleXEditor (SampleXProcessor& p)
    : AudioProcessorEditor (p), processor (p), waveform (p), cuePanel (p), contextBar (p), vintageBar (p), flipPanel (p), exportPanel (p, flipPanel),
      smartCutPanel (p, waveform), heritagePanel (p), pads (p)
{
    theme::apply (preferences().getIntValue ("edition", 0) == 1 ? theme::Edition::midnight : theme::Edition::heritage);
    lookAndFeel.refreshColours();
    setLookAndFeel (&lookAndFeel);
    tooltips.setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (content);
    for (auto* c : { static_cast<juce::Component*> (&waveform), static_cast<juce::Component*> (&cuePanel),
                     static_cast<juce::Component*> (&contextBar), static_cast<juce::Component*> (&vintageBar),
                     static_cast<juce::Component*> (&flipPanel), static_cast<juce::Component*> (&pads) })
        content.addAndMakeVisible (c);
    content.addChildComponent (smartCutPanel);
    content.addChildComponent (heritagePanel);
    content.addChildComponent (exportPanel);

    for (auto* b : { &playButton, &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton, &deleteButton,
                     &lockButton, &undoButton, &redoButton, &chopButton, &smartCutButton, &heritageToolButton, &exportToolButton, &heritageButton, &midnightButton })
    {
        b->setWantsKeyboardFocus (false);
        content.addAndMakeVisible (*b);
    }

    for (auto* b : { &playButton, &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton, &deleteButton,
                     &lockButton, &undoButton, &redoButton, &chopButton, &smartCutButton, &heritageToolButton })
        darkKey (*b);

    exportToolButton.setTooltip ("Record what you play or render a cue, and export a WAV for Suno (or any DAW).");
    exportToolButton.setColour (juce::TextButton::buttonColourId, theme::brandCopper);
    exportToolButton.onClick = [this] { toggleExport(); };
    exportPanel.onClosed = [this]
    {
        exportToolButton.setToggleState (false, juce::dontSendNotification);
        overlayChanged();
    };

    playButton.setTooltip ("Plays the whole sample from the start; click again to stop (space bar when no cue is selected).");
    playButton.onClick = [this]
    {
        if (processor.isPreviewing())
            processor.stopPreview();
        else
            processor.startPreview();
    };

    loadButton.setButtonText ("LOAD");
    relinkButton.setButtonText ("RELINK");
    loadButton.setTooltip ("Load audio files (or drop them anywhere in the window, also from a DAW track).");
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
        smartCutButton.setToggleState (false, juce::dontSendNotification);
        overlayChanged();
    };

    heritageToolButton.setTooltip ("Vintage machine character for the selected cue, all details (inspired by classic samplers).");
    heritageToolButton.onClick = [this] { toggleHeritage(); };
    heritagePanel.onClosed = [this]
    {
        heritageToolButton.setToggleState (false, juce::dontSendNotification);
        vintageBar.setDnaOpen (false);
        overlayChanged();
    };
    vintageBar.onOpenDna = [this] { toggleHeritage(); };

    flipPanel.getBank = [this] { return pads.getBank(); };
    flipPanel.onOpenSmartCut = [this] { if (! smartCutPanel.isOpen()) toggleSmartCut(); };

    heritageButton.setButtonText ("HERITAGE");
    midnightButton.setButtonText ("MIDNIGHT");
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

    sourceBox.setTextWhenNothingSelected ("No sample loaded");
    sourceBox.setTooltip ("Sources of this project");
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
        content.repaint();
    };
    pads.setBank (0);
    pads.setKeys (PadGrid::keysFromString (preferences().getValue ("padKeys", PadGrid::keysToString (PadGrid::defaultKeys()))));
    pads.onKeysChanged = [this]
    {
        preferences().setValue ("padKeys", PadGrid::keysToString (pads.getKeys()));
        preferences().saveIfNeeded();
    };

    fullLevelButton.setClickingTogglesState (true);
    fullLevelButton.setWantsKeyboardFocus (false);
    fullLevelButton.setTooltip ("Every note plays at full velocity (pads, computer keys and MIDI).");
    fullLevelButton.onClick = [this] { processor.setFullLevel (fullLevelButton.getToggleState()); };
    content.addAndMakeVisible (fullLevelButton);

    // Master effects and output (automatable parameters).
    const auto setupFx = [this] (FxKnob& k, juce::AudioParameterFloat* param, const char* l1, const char* l2, const char* tip, double def)
    {
        k.line1 = l1;
        k.line2 = l2;
        k.slider.setWantsKeyboardFocus (false);
        k.slider.setPopupDisplayEnabled (true, true, nullptr);
        k.slider.setTooltip (tip);
        k.attachment = std::make_unique<juce::SliderParameterAttachment> (*param, k.slider);
        k.slider.setDoubleClickReturnValue (true, def);
        k.slider.onValueChange = [this, &k] { content.repaint (k.textArea); };
        content.addAndMakeVisible (k.slider);
    };
    setupFx (tapeKnob, processor.fxTape, "TAPE", "SATURATION", "Soft tape-style saturation on the sum (0 = off).", 0.0);
    setupFx (crushKnob, processor.fxCrush, "BIT", "CRUSH", "Bit depth and sample-rate reduction on the sum (0 = off).", 0.0);
    setupFx (filterKnob, processor.fxFilter, "FILTER", "(LP / HP)", "Left: low-pass, right: high-pass, centre = off.", 0.0);
    setupFx (spaceKnob, processor.fxSpace, "REVERB /", "SPACE", "Room reverb on the sum (0 = off).", 0.0);
    setupFx (outputKnob, processor.outputGain, "MASTER", "VOLUME", "Output level in dB.", 0.0);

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
    pads.setTooltip ("Computer keys play the pads; right-click a pad to change its key. "
                     "Drag a selection or cue onto a pad to map it.");

    setWantsKeyboardFocus (true);
    lastInfo = describeSource();
    addCueButton.setEnabled (false);

    // Fixed aspect ratio: the design is scaled as a whole.
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (static_cast<double> (baseWidth) / baseHeight);
    setResizeLimits (juce::roundToInt (baseWidth * 0.6f), juce::roundToInt (baseHeight * 0.6f), baseWidth * 2, baseHeight * 2);
    content.setBounds (0, 0, baseWidth, baseHeight);
    layoutContent();

    // 1280 x 960 is tall for laptop screens: start at 85 % until the user picks a size.
    const auto scale = static_cast<float> (preferences().getDoubleValue ("uiScale", 0.85));
    setSize (juce::roundToInt (baseWidth * juce::jlimit (0.6f, 2.0f, scale)), juce::roundToInt (baseHeight * juce::jlimit (0.6f, 2.0f, scale)));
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
    sendLookAndFeelChange();
    refreshControls();
    repaint();
}

void SampleXEditor::setUiScale (float scale)
{
    scale = juce::jlimit (0.6f, 2.0f, scale);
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
    constexpr int margin = 14;
    const auto full = juce::Rectangle<int> (0, 0, baseWidth, baseHeight);

    // Header ---------------------------------------------------------------------------
    headerArea = full.withHeight (86).reduced (margin, 6);
    {
        auto h = headerArea;
        wordmarkArea = h.removeFromLeft (420);
        tabsArea = h.removeFromRight (330);
        displayArea = h.withSizeKeepingCentre (juce::jmin (440, h.getWidth() - 20), 66);

        auto d = displayArea.reduced (12, 7);
        auto top = d.removeFromTop (28);
        top.removeFromLeft (64); // "SAMPLE:" label
        nextSourceButton.setBounds (top.removeFromRight (26));
        top.removeFromRight (2);
        prevSourceButton.setBounds (top.removeFromRight (26));
        top.removeFromRight (6);
        sourceBox.setBounds (top);
        d.removeFromTop (5);
        auto bottom = d.removeFromTop (22);
        loadButton.setBounds (bottom.removeFromRight (64));
        bottom.removeFromRight (6);
        relinkButton.setBounds (bottom.removeFromRight (72));

        auto t = tabsArea.withTrimmedTop (2);
        auto tabs = t.removeFromTop (28);
        scaleBox.setBounds (tabs.removeFromRight (78));
        tabs.removeFromRight (8);
        midnightButton.setBounds (tabs.removeFromRight (104));
        tabs.removeFromRight (4);
        heritageButton.setBounds (tabs.removeFromRight (104));
        statusRow = t.withTrimmedTop (8).withHeight (20);
    }

    // Dark panel -----------------------------------------------------------------------
    wavePanel = juce::Rectangle<int> (margin, 94, baseWidth - 2 * margin, 370);
    {
        auto w = wavePanel.reduced (12, 10);
        auto bottomRow = w.removeFromBottom (82);
        w.removeFromBottom (10);

        flipArea = w.removeFromRight (250);
        w.removeFromRight (12);

        toolbarArea = w.removeFromTop (28);
        auto t = toolbarArea;
        playButton.setBounds (t.removeFromLeft (70));
        t.removeFromLeft (10);
        for (auto* b : { &addCueButton, &deleteButton, &lockButton })
        {
            b->setBounds (t.removeFromLeft (70));
            t.removeFromLeft (4);
        }
        t.removeFromLeft (8);
        for (auto* b : { &undoButton, &redoButton })
        {
            b->setBounds (t.removeFromLeft (56));
            t.removeFromLeft (4);
        }
        t.removeFromLeft (8);
        chopButton.setBounds (t.removeFromLeft (96));
        t.removeFromLeft (4);
        smartCutButton.setBounds (t.removeFromLeft (84));
        t.removeFromLeft (4);
        heritageToolButton.setBounds (t.removeFromLeft (84));
        t.removeFromLeft (4);
        exportToolButton.setBounds (t.removeFromLeft (80));

        // Zoom buttons of the waveform live in the toolbar, right-aligned.
        const auto zoom = waveform.getZoomButtons(); // + - Sel Fit, placed from the right
        for (size_t i = 0; i < zoom.size(); ++i)
        {
            content.addAndMakeVisible (zoom[i]);
            zoom[i]->setBounds (t.removeFromRight (i < 2 ? 30 : 44));
            t.removeFromRight (4);
        }

        w.removeFromTop (6);
        waveArea = w;
        flipPanel.setBounds (flipArea);

        vintageArea = bottomRow.removeFromLeft (540);
        bottomRow.removeFromLeft (12);
        contextArea = bottomRow;
        vintageBar.setBounds (vintageArea.reduced (12, 0).withTrimmedTop (24).withTrimmedBottom (6));
        contextBar.setBounds (contextArea.reduced (12, 0).withTrimmedTop (22).withTrimmedBottom (4));

        // SmartCut and the Heritage details open over the lower part of the panel; the
        // waveform shrinks so the cut preview stays visible.
        overlayArea = juce::Rectangle<int> (waveArea.getX(), wavePanel.getBottom() - 10 - 176, waveArea.getRight() - waveArea.getX(), 176);
        smartCutPanel.setBounds (overlayArea);
        heritagePanel.setBounds (overlayArea);
        exportPanel.setBounds (overlayArea);
        overlayChanged();
    }

    // Performance zone -------------------------------------------------------------------
    perfArea = juce::Rectangle<int> (margin, wavePanel.getBottom() + 14, baseWidth - 2 * margin, 360);
    {
        auto p = perfArea.reduced (6, 4);
        bankArea = p.removeFromLeft (204);
        p.removeFromLeft (22);
        paramArea = p.removeFromRight (300);
        p.removeFromRight (22);
        padArea = p;
        pads.setBounds (padArea);
        cuePanel.setBounds (paramArea);

        auto b = bankArea;
        b.removeFromTop (24);
        auto row = b.removeFromTop (32);
        const int w = row.getWidth() / 4;
        for (auto& button : bankButtons)
            button.setBounds (row.removeFromLeft (w).reduced (3, 0));
        b.removeFromTop (14);
        fullLevelButton.setBounds (b.removeFromTop (40).reduced (3, 0));
        b.removeFromTop (14);
        keyModeBox.setBounds (b.removeFromTop (28).reduced (3, 0));
        b.removeFromTop (4);
        layerButton.setBounds (b.removeFromTop (24).reduced (3, 0));
        b.removeFromTop (14);
        globalArea = b;
        b.removeFromTop (22);
        const int kw = b.getWidth() / 2;
        globalPitchKnob.setBounds (b.removeFromLeft (kw).withSizeKeepingCentre (90, juce::jmin (b.getHeight(), 112)));
        globalFineKnob.setBounds (b.withSizeKeepingCentre (90, juce::jmin (b.getHeight(), 112)));
    }

    // Master effects row ---------------------------------------------------------------
    fxArea = juce::Rectangle<int> (0, perfArea.getBottom() + 10, baseWidth, 80);
    {
        auto f = fxArea.reduced (margin + 14, 10);
        meterArea = f.removeFromRight (40).reduced (4, 2);
        f.removeFromRight (16);
        const int cell = f.getWidth() / 5;
        for (auto* k : fxKnobs())
        {
            auto c = f.removeFromLeft (cell);
            k->slider.setBounds (c.removeFromLeft (60).withSizeKeepingCentre (58, 58));
            k->textArea = c.withTrimmedLeft (10);
        }
    }

    footerArea = juce::Rectangle<int> (margin + 6, fxArea.getBottom() + 2, baseWidth - 2 * (margin + 6), baseHeight - fxArea.getBottom() - 4);
}

void SampleXEditor::overlayChanged()
{
    const bool overlay = smartCutPanel.isOpen() || heritagePanel.isOpen() || exportPanel.isOpen();
    auto w = waveArea;
    if (overlay)
        w.setBottom (overlayArea.getY() - 8);
    waveform.setBounds (w);
    vintageBar.setVisible (! overlay);
    contextBar.setVisible (! overlay);
    content.repaint();
}

//==============================================================================
void SampleXEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::chassisIvory);
}

void SampleXEditor::drawWordmark (juce::Graphics& g, juce::Rectangle<float> area)
{
    // "MZO / BEATZ" stacked, then "SAMPLE" + a geometric copper X (own design, no font glyph).
    auto a = area;
    auto mzo = a.removeFromLeft (78.0f);
    g.setColour (theme::textGraphite);
    g.setFont (theme::heading (31.0f));
    g.drawText ("MZO", mzo.withHeight (36.0f).withY (area.getY() + 4.0f), juce::Justification::centredLeft);
    g.setFont (theme::heading (21.0f));
    g.drawText ("BEATZ", mzo.withHeight (24.0f).withY (area.getY() + 40.0f), juce::Justification::centredLeft);
    a.removeFromLeft (10.0f);

    const float h = 44.0f;
    const auto font = theme::heading (h * 1.2f);
    g.setFont (font);
    const float textW = juce::GlyphArrangement::getStringWidth (font, "SAMPLE");
    g.drawText ("SAMPLE", juce::Rectangle<float> (a.getX(), area.getY(), textW + 4.0f, h + 6.0f), juce::Justification::centredLeft);

    const auto x = juce::Rectangle<float> (a.getX() + textW + 6.0f, area.getY() + 8.0f, h * 0.9f, h * 0.82f);
    juce::Path p;
    p.startNewSubPath (x.getX(), x.getY());
    p.lineTo (x.getRight(), x.getBottom());
    p.startNewSubPath (x.getRight(), x.getY());
    p.lineTo (x.getX(), x.getBottom());
    g.setColour (theme::brandCopper);
    g.strokePath (p, juce::PathStrokeType (7.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    g.setColour (theme::ledAmber.withAlpha (0.55f));
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

    g.setColour (theme::textMuted);
    g.setFont (theme::label (13.0f, false));
    g.drawText (juce::String::fromUTF8 ("SAMPLING INSTRUMENT  \xe2\x80\xa2  v") + JucePlugin_VersionString,
                juce::Rectangle<float> (a.getX() + 2.0f, area.getY() + h + 10.0f, 320.0f, 16.0f), juce::Justification::centredLeft);
}

void SampleXEditor::drawStatusDisplay (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto f = r.toFloat();
    g.setColour (theme::chassisEdge.darker (0.4f));
    g.fillRoundedRectangle (f.expanded (3.0f), 8.0f);
    g.setColour (theme::displayLcd);
    g.fillRoundedRectangle (f, 6.0f);

    auto d = r.reduced (12, 7);
    auto top = d.removeFromTop (28);
    g.setFont (theme::label (15.0f));
    g.setColour (theme::textOnDarkMuted);
    g.drawText ("SAMPLE:", top.removeFromLeft (64), juce::Justification::centredLeft);

    d.removeFromTop (5);
    auto bottom = d.removeFromTop (22);
    // Tags from the analysis (only what was actually found).
    juce::StringArray tags;
    if (const auto& a = flipPanel.getAnalysis())
    {
        tags.add (a->drumLoop ? "DRUM LOOP" : "SAMPLE");
        if (a->bpm > 0.0)
            tags.add (juce::String (a->bpm, 1) + " BPM");
        if (a->keyConfidence > 0.2f)
            tags.add (core::keyName (a->keyRoot, a->minor));
    }
    else if (const auto* slot = processor.getActiveSlot(); slot != nullptr && slot->asset != nullptr)
        tags.add (slot->asset->isComplete() ? "ANALYSING" : "LOADING");

    g.setFont (theme::value (12.5f));
    g.setColour (theme::ledAmber);
    juce::String text;
    for (const auto& t : tags)
        text << "[" << t << "] ";
    g.drawText (text, bottom.withWidth (bottom.getWidth() - 150), juce::Justification::centredLeft, true);
}

void SampleXEditor::drawMeter (juce::Graphics& g, juce::Rectangle<int> r, float level, float peakHold)
{
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (r.toFloat(), 3.0f);
    auto inner = r.reduced (3);
    const int segments = 16;
    const float segH = static_cast<float> (inner.getHeight()) / segments;
    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const float holdDb = juce::Decibels::gainToDecibels (peakHold, -60.0f);

    for (int i = 0; i < segments; ++i)
    {
        const float segDb = -60.0f + 63.0f * static_cast<float> (i + 1) / segments; // top segment = +3 dB
        const auto seg = juce::Rectangle<float> (static_cast<float> (inner.getX()), static_cast<float> (inner.getBottom()) - (i + 1) * segH,
                                                 static_cast<float> (inner.getWidth()), segH).reduced (0.0f, 0.8f);
        const auto colour = segDb > 0.0f ? theme::cueRust : segDb > -9.0f ? theme::meterAmber : theme::meterGreen;
        const bool lit = db >= segDb - 63.0f / segments || (holdDb >= segDb - 63.0f / segments && holdDb < segDb);
        g.setColour (lit ? colour : colour.withAlpha (0.13f));
        g.fillRect (seg);
    }
}

void SampleXEditor::drawBox (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, bool dark)
{
    const auto f = r.toFloat();
    g.setColour (dark ? theme::panelLine : theme::chassisEdge);
    g.drawRoundedRectangle (f.reduced (0.5f), 6.0f, 1.2f);

    g.setFont (theme::label (16.0f));
    const auto w = juce::GlyphArrangement::getStringWidthInt (theme::label (16.0f), title) + 14;
    const auto t = juce::Rectangle<int> (r.getX() + 12, r.getY() - 9, w, 18);
    g.setColour (dark ? theme::panelGraphite : theme::chassisIvory);
    g.fillRect (t);
    g.setColour (dark ? theme::textOnDark : theme::textGraphite);
    g.drawText (title, t.withTrimmedLeft (5), juce::Justification::centredLeft);
}

void SampleXEditor::paintContent (juce::Graphics& g)
{
    const auto bounds = content.getLocalBounds().toFloat();
    g.setColour (theme::chassisIvory);
    g.fillRect (bounds);

    // Header.
    drawWordmark (g, wordmarkArea.toFloat());
    drawStatusDisplay (g, displayArea);
    {
        // Status row: only measured values (docs/DESIGN_SYSTEM.md, deviation 7).
        const auto mb = static_cast<double> (processor.getSampleMemoryBytes()) / (1024.0 * 1024.0);
        const std::pair<juce::String, juce::String> items[] = {
            { "CPU:", juce::String (processor.getCpuLoad() * 100.0f, 1) + "%" },
            { "VOICES:", juce::String (processor.getSoundingVoices()) + "/128" },
            { "RATE:", juce::String (processor.getSampleRate() > 0.0 ? processor.getSampleRate() / 1000.0 : 0.0, 1) + "k" },
            { "RAM:", juce::String (mb, mb < 10.0 ? 1 : 0) + " MB" },
        };
        auto s = statusRow;
        const int w = s.getWidth() / 4;
        for (const auto& [name, value] : items)
        {
            auto cell = s.removeFromLeft (w);
            g.setFont (theme::label (13.5f, false));
            g.setColour (theme::textMuted);
            const int nameW = juce::GlyphArrangement::getStringWidthInt (theme::label (13.5f, false), name + " ");
            g.drawText (name, cell.removeFromLeft (nameW), juce::Justification::centredLeft);
            g.setColour (theme::textGraphite);
            g.setFont (theme::label (13.5f));
            g.drawText (value, cell, juce::Justification::centredLeft);
        }
    }

    // Dark panel.
    const auto wp = wavePanel.toFloat();
    g.setColour (theme::chassisEdge.darker (0.45f));
    g.fillRoundedRectangle (wp.expanded (3.0f), 10.0f);
    g.setColour (theme::panelGraphite);
    g.fillRoundedRectangle (wp, 8.0f);

    if (vintageBar.isVisible())
    {
        drawBox (g, vintageArea, "VINTAGE SAMPLER CHARACTER", true);
        drawBox (g, contextArea, "CONTEXTUAL CONTROLS", true);
    }

    // Performance zone.
    g.setColour (theme::textGraphite);
    g.setFont (theme::label (17.0f));
    g.drawText ("BANK:", bankArea.withHeight (20), juce::Justification::centredLeft);
    g.setColour (theme::chassisEdge);
    g.drawVerticalLine (bankArea.getRight() + 11, static_cast<float> (perfArea.getY() + 8), static_cast<float> (perfArea.getBottom() - 8));
    g.drawVerticalLine (paramArea.getX() - 11, static_cast<float> (perfArea.getY() + 8), static_cast<float> (perfArea.getBottom() - 8));
    {
        auto title = globalArea.withHeight (20);
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (14.0f));
        g.drawText ("GLOBAL PITCH", title.removeFromLeft (title.getWidth() / 2), juce::Justification::centred);
        g.drawText ("FINE", title, juce::Justification::centred);
    }

    // Master effects row.
    g.setColour (theme::chassisShade);
    g.fillRect (fxArea);
    g.setColour (theme::chassisEdge);
    g.drawHorizontalLine (fxArea.getY(), 0.0f, static_cast<float> (baseWidth));
    g.drawHorizontalLine (fxArea.getBottom() - 1, 0.0f, static_cast<float> (baseWidth));
    for (auto* k : fxKnobs())
    {
        auto t = k->textArea;
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (16.0f));
        g.drawText (k->line1, t.removeFromTop (t.getHeight() / 2 - 8).withTrimmedTop (2), juce::Justification::bottomLeft);
        g.drawText (k->line2, t.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (theme::textMuted);
        g.setFont (theme::value (12.0f));
        g.drawText (k->slider.getTextFromValue (k->slider.getValue()), t.removeFromTop (16), juce::Justification::centredLeft);
    }
    auto m = meterArea;
    drawMeter (g, m.removeFromLeft (m.getWidth() / 2 - 1), meterL, holdL);
    m.removeFromLeft (2);
    drawMeter (g, m, meterR, holdR);

    // Status line.
    g.setColour (theme::textMuted);
    g.setFont (theme::label (13.0f, false));
    g.drawText (lastInfo, footerArea.withTrimmedRight (160), juce::Justification::centredLeft, true);
    g.drawText (juce::String::fromUTF8 ("MZO BEATZ \xc2\xa9 2026"), footerArea, juce::Justification::centredRight);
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

    if (key == juce::KeyPress::escapeKey && exportPanel.isOpen())
    {
        exportPanel.close();
        return true;
    }

    if (key == juce::KeyPress::escapeKey)
    {
        // Nothing open: deselect, so the space bar plays the whole sample.
        processor.stopPreview();
        processor.selectCue ({});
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

    if (key == juce::KeyPress::spaceKey && processor.getCues().find (processor.getSelectedCue()) == nullptr)
    {
        if (processor.isPreviewing())
            processor.stopPreview();
        else
            processor.startPreview();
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
    exportPanel.close();
    smartCutButton.setToggleState (true, juce::dontSendNotification);
    smartCutPanel.open();
    overlayChanged();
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
    exportPanel.close();
    heritageToolButton.setToggleState (true, juce::dontSendNotification);
    vintageBar.setDnaOpen (true);
    heritagePanel.open();
    overlayChanged();
}

void SampleXEditor::toggleExport()
{
    if (exportPanel.isOpen())
    {
        exportPanel.close();
        return;
    }

    smartCutPanel.close();
    heritagePanel.close();
    exportToolButton.setToggleState (true, juce::dontSendNotification);
    exportPanel.open();
    overlayChanged();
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
        content.repaint (footerArea);
    }

    addCueButton.setEnabled (waveform.getSelection().has_value());
    smartCutPanel.poll();
    {
        const bool hadAnalysis = flipPanel.getAnalysis().has_value();
        flipPanel.poll();
        if (hadAnalysis != flipPanel.getAnalysis().has_value())
            content.repaint (displayArea);
    }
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
    content.repaint (statusRow);
}

void SampleXEditor::refreshControls()
{
    lastRevision = processor.getRevision();
    lastInfo = describeSource();
    cuePanel.refresh();
    contextBar.refresh();
    vintageBar.refresh();
    heritagePanel.refresh();
    fullLevelButton.setToggleState (processor.getFullLevel(), juce::dontSendNotification);
    pads.refresh();
    keyModeBox.setSelectedId (static_cast<int> (processor.getKeyMode()) + 1, juce::dontSendNotification);
    layerButton.setToggleState (processor.getLayerOnCollision(), juce::dontSendNotification);
    chopButton.setToggleState (processor.isLiveChopping(), juce::dontSendNotification);
    playButton.setToggleState (processor.isPreviewing(), juce::dontSendNotification);
    playButton.setButtonText (processor.isPreviewing() ? "STOP" : "PLAY");
    chopButton.setButtonText (processor.isLiveChopping() ? "Stop Chop (" + juce::String (processor.getNumChopMarks()) + ")" : "Live Chop");
    heritageButton.setToggleState (theme::current() == theme::Edition::heritage, juce::dontSendNotification);
    midnightButton.setToggleState (theme::current() == theme::Edition::midnight, juce::dontSendNotification);
    layerButton.setColour (juce::ToggleButton::textColourId, theme::textGraphite);
    for (auto* k : { &globalPitchKnob, &globalFineKnob })
        k->setColour (juce::Slider::textBoxTextColourId, theme::textGraphite);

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
        return "Drop audio files anywhere in the window (also from a DAW track) or press Load. WAV, AIFF, FLAC, OGG, MP3.";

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
