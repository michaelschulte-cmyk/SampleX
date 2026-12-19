#include "PluginEditor.h"
#include "StemEngine.h"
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
    : AudioProcessorEditor (p), processor (p), waveform (p), cuePanel (p), contextBar (p), cueStrip (p), sourceDnaPanel (p), flipPanel (p), exportPanel (p, flipPanel),
      smartCutPanel (p, waveform), heritagePanel (p), pads (p)
{
    theme::apply (preferences().getIntValue ("edition", 0) == 1 ? theme::Edition::midnight : theme::Edition::heritage);
    lookAndFeel.refreshColours();
    setLookAndFeel (&lookAndFeel);
    tooltips.setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (content);
    for (auto* c : { static_cast<juce::Component*> (&waveform), static_cast<juce::Component*> (&cueStrip),
                     static_cast<juce::Component*> (&pads) })
        content.addAndMakeVisible (c);
    for (auto* c : { static_cast<juce::Component*> (&smartCutPanel), static_cast<juce::Component*> (&heritagePanel),
                     static_cast<juce::Component*> (&exportPanel), static_cast<juce::Component*> (&sourceDnaPanel),
                     static_cast<juce::Component*> (&flipPanel), static_cast<juce::Component*> (&cuePanel),
                     static_cast<juce::Component*> (&contextBar) })
        content.addChildComponent (c);

    for (auto* b : { &playButton, &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton,
                     &undoButton, &redoButton, &chopButton, &smartCutButton, &heritageToolButton, &exportToolButton, &heritageButton, &midnightButton,
                     &flipButton, &resampleButton, &stemsButton, &inputButton, &abButton, &fxButton })
    {
        b->setWantsKeyboardFocus (false);
        content.addAndMakeVisible (*b);
    }
    // Delete and lock live in the cue controls now; the buttons stay for the keyboard paths.
    content.addChildComponent (deleteButton);
    content.addChildComponent (lockButton);
    closeMoreButton.setWantsKeyboardFocus (false);
    content.addChildComponent (closeMoreButton);
    closeMoreButton.onClick = [this] { toggleMore(); };

    for (auto* b : { &playButton, &loadButton, &prevSourceButton, &nextSourceButton, &relinkButton, &addCueButton, &deleteButton,
                     &lockButton, &chopButton, &smartCutButton, &heritageToolButton, &resampleButton, &stemsButton, &inputButton, &closeMoreButton })
        darkKey (*b);

    addCueButton.setButtonText ("SET CUE");
    addCueButton.setTooltip ("Turns the selection into a cue on the next free pad (Enter). Or hold the waveform and press a key or pad.");
    chopButton.setButtonText ("LIVE CHOP");
    smartCutButton.setButtonText ("AUTO CHOP");
    heritageToolButton.setButtonText ("HERITAGE");
    flipButton.setColour (juce::TextButton::buttonColourId, theme::brandCopper);
    flipButton.setTooltip ("Sample Flip: rule-based analysis of the whole sample (tempo, key, hits) and a new flip on the pads. "
                           "No trained model is involved.");
    flipButton.onClick = [this] { toggleFlip(); };
    resampleButton.setTooltip ("Renders the selected cue as it sounds (pitch, speed, medium, machine, effects) into a new sample. "
                               "The original stays.");
    resampleButton.onClick = [this] { resampleSelectedCue(); };
    stemsButton.setTooltip ("Splits the sample into vocals, drums, bass and other with a trained model (Spleeter 4 stems by Deezer, MIT), "
                            "computed by SampleX itself on this computer. The stems land on free pads and become new samples; the original stays. "
                            "Click again to stop.");
    stemsButton.onClick = [this]
    {
        if (processor.getStemStatus().running)
            processor.cancelStemSplit();
        else if (! SampleXProcessor::isStemModelInstalled())
            showStemProblem ("The stem model is not installed.\n\nThe SampleX installer puts it in /Library/Application Support/MZO Beatz/SampleX/Stems "
                             "(option \"Stem separation\" during installation). Expected file: " + juce::String (StemEngine::modelFileName) + ".");
        else if (! processor.startStemSplit())
            resampleStatus = "Load a sample first (and let it finish loading).";
        content.repaint (footerArea);
    };

    inputButton.setTooltip ("Source DNA: the recording medium the sample came from (Clean, Vinyl, Reel, Cassette). Opens the panel.");
    inputButton.onClick = [this] { toggleSourceDna(); };
    sourceDnaPanel.onClosed = [this] { inputButton.setToggleState (false, juce::dontSendNotification); overlayChanged(); };
    abButton.setClickingTogglesState (true);
    abButton.setTooltip ("A/B: hold the comparison on to hear the original sample without its Source DNA (level matched).");
    abButton.onClick = [this] { processor.setMediaCompare (abButton.getToggleState()); };
    fxButton.setTooltip ("Output effects (tape, crush, filter, space), master volume and global pitch.");
    fxButton.onClick = [this] { toggleFx(); };
    cueStrip.onMore = [this] { toggleMore(); };
    cueStrip.getSelectedNotes = [this] { return pads.getSelectedNotes(); };
    pads.onSelectionChanged = [this] { cueStrip.repaint(); };

    snapBox.addItemList ({ "SNAP: OFF", "SNAP: TRANSIENT", "SNAP: BEAT", "SNAP: ZERO" }, 1);
    snapBox.setSelectedId (2, juce::dontSendNotification);
    snapBox.setTooltip ("Cue edges and selections snap to hits, beats or zero crossings. Hold Cmd/Ctrl while dragging to bypass.");
    snapBox.onChange = [this] { waveform.setSnapMode (static_cast<WaveformView::Snap> (snapBox.getSelectedId() - 1)); };
    snapBox.setWantsKeyboardFocus (false);
    content.addAndMakeVisible (snapBox);

    holdBox.addItemList ({ "HOLD: TO NEXT HIT", "HOLD: 1 BEAT", "HOLD: 1 BAR", "HOLD: 0.5 S" }, 1);
    holdBox.setSelectedId (preferences().getIntValue ("holdLength", 0) + 1, juce::dontSendNotification);
    waveform.setHoldLength (static_cast<WaveformView::HoldLength> (holdBox.getSelectedId() - 1));
    holdBox.setTooltip ("Hold. Press. Play.: hold the mouse in the waveform and press a key, pad or MIDI note. "
                        "A cue starts there with this length (or the range you drag) and plays from the next press.");
    holdBox.onChange = [this]
    {
        waveform.setHoldLength (static_cast<WaveformView::HoldLength> (holdBox.getSelectedId() - 1));
        preferences().setValue ("holdLength", holdBox.getSelectedId() - 1);
        preferences().saveIfNeeded();
    };
    holdBox.setWantsKeyboardFocus (false);
    content.addAndMakeVisible (holdBox);

    exportToolButton.setTooltip ("Record what you play or render a cue, and export a WAV for Suno (or any DAW).");
    darkKey (exportToolButton);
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
        overlayChanged();
    };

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
    content.addChildComponent (layerButton);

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

    repeatBox.addItem ("NOTE REPEAT: OFF", 1);
    for (int i = 0; i < SampleXProcessor::numRepeatRates; ++i)
        repeatBox.addItem ("REPEAT " + juce::String (SampleXProcessor::repeatRateName (i)), i + 2);
    repeatBox.setSelectedId (1, juce::dontSendNotification);
    repeatBox.setWantsKeyboardFocus (false);
    repeatBox.setTooltip ("Note Repeat: held pads and notes repeat at this rate, on the host's grid while it plays "
                          "(otherwise at the sample's tempo, or 120 BPM). T = triplets.");
    repeatBox.onChange = [this]
    {
        const int id = repeatBox.getSelectedId();
        processor.setNoteRepeat (id > 1);
        if (id > 1)
            processor.setNoteRepeatRate (id - 2);
    };
    content.addAndMakeVisible (repeatBox);

    levelsBox.addItem ("16 LEVELS: OFF", 1);
    levelsBox.addItem ("16 LEVELS: PITCH", 2);
    levelsBox.addItem ("16 LEVELS: VELOCITY", 3);
    levelsBox.addItem ("16 LEVELS: RELEASE", 4);
    levelsBox.addItem ("16 LEVELS: START", 5);
    levelsBox.setSelectedId (1, juce::dontSendNotification);
    levelsBox.setWantsKeyboardFocus (false);
    levelsBox.setTooltip ("16 Levels: the 16 pads of this bank play the selected cue in 16 steps "
                          "(pitch -7 to +8 semitones, level, release or start point). Off gives the pads back.");
    levelsBox.onChange = [this]
    {
        const auto mode = static_cast<SampleXProcessor::SixteenLevels> (juce::jlimit (0, 4, levelsBox.getSelectedId() - 1));
        processor.setSixteenLevels (mode, processor.getSelectedCue(), pads.getBank());
        if (mode != SampleXProcessor::SixteenLevels::off && processor.getSixteenLevels() == SampleXProcessor::SixteenLevels::off)
            levelsBox.setSelectedId (1, juce::dontSendNotification); // no cue selected
        pads.repaint();
    };
    content.addAndMakeVisible (levelsBox);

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
        content.addChildComponent (k.slider);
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
        content.addChildComponent (*k);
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

    const auto scale = static_cast<float> (preferences().getDoubleValue ("uiScale", 0.9));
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

    // Header (low): wordmark, sample display, sample input, edit and view controls. ---------
    headerArea = full.withHeight (66).reduced (margin, 6);
    {
        auto h = headerArea;
        wordmarkArea = h.removeFromLeft (250);
        h.removeFromLeft (10);
        displayArea = h.removeFromLeft (440);
        h.removeFromLeft (14);
        inputArea = h.removeFromLeft (210);
        h.removeFromLeft (14);
        tabsArea = h;

        auto d = displayArea.reduced (12, 6);
        auto top = d.removeFromTop (24);
        loadButton.setBounds (top.removeFromRight (64));
        top.removeFromRight (6);
        nextSourceButton.setBounds (top.removeFromRight (24));
        top.removeFromRight (2);
        prevSourceButton.setBounds (top.removeFromRight (24));
        top.removeFromRight (6);
        sourceBox.setBounds (top);
        relinkButton.setBounds (d.withTrimmedTop (4).removeFromRight (72));

        inputButton.setBounds (inputArea.reduced (10, 6).withTrimmedTop (16));

        auto t = tabsArea;
        auto row1 = t.removeFromTop (26);
        scaleBox.setBounds (row1.removeFromRight (72));
        row1.removeFromRight (6);
        abButton.setBounds (row1.removeFromRight (48));
        row1.removeFromRight (10);
        redoButton.setBounds (row1.removeFromRight (48));
        row1.removeFromRight (4);
        undoButton.setBounds (row1.removeFromRight (48));
        t.removeFromTop (4);
        auto row2 = t.removeFromTop (22);
        midnightButton.setBounds (row2.removeFromRight (88));
        row2.removeFromRight (4);
        heritageButton.setBounds (row2.removeFromRight (88));
    }

    // Dark waveform panel, about 54 % of the height. --------------------------------------
    wavePanel = juce::Rectangle<int> (margin, 72, baseWidth - 2 * margin, 448);
    {
        auto w = wavePanel.reduced (12, 10);
        toolbarArea = w.removeFromTop (28);
        auto t = toolbarArea;
        playButton.setBounds (t.removeFromLeft (78));

        const auto zoom = waveform.getZoomButtons(); // + - Sel Fit, placed from the right
        for (size_t i = 0; i < zoom.size(); ++i)
        {
            content.addAndMakeVisible (zoom[i]);
            zoom[i]->setBounds (t.removeFromRight (i < 2 ? 30 : 44));
            t.removeFromRight (4);
        }
        t.removeFromRight (8);
        snapBox.setBounds (t.removeFromRight (170));
        t.removeFromRight (6);
        holdBox.setBounds (t.removeFromRight (180));
        w.removeFromTop (6);

        actionRow = w.removeFromBottom (32);
        w.removeFromBottom (4);
        infoRow = w.removeFromBottom (20);
        w.removeFromBottom (2);
        waveArea = w;

        auto a = actionRow;
        juce::Button* actions[] = { &addCueButton, &chopButton, &smartCutButton, &flipButton, &heritageToolButton, &exportToolButton, &resampleButton, &stemsButton };
        const int gap = 8;
        const int aw = (a.getWidth() - gap * 7) / 8;
        for (auto* b : actions)
        {
            b->setBounds (a.removeFromLeft (aw));
            a.removeFromLeft (gap);
        }

        flipArea = waveArea.withLeft (waveArea.getRight() - 400).withBottom (infoRow.getBottom());
        flipPanel.setBounds (flipArea);

        // SmartCut, Heritage, Export and Source DNA open over the lower part of the waveform;
        // the waveform shrinks so what they change stays visible.
        overlayArea = waveArea.withTop (waveArea.getBottom() - 176);
        smartCutPanel.setBounds (overlayArea);
        heritagePanel.setBounds (overlayArea);
        exportPanel.setBounds (overlayArea);
        sourceDnaPanel.setBounds (overlayArea);
    }

    // Bottom zone: bank row and pads, compact cue controls. ---------------------------------
    perfArea = juce::Rectangle<int> (margin, wavePanel.getBottom() + 10, baseWidth - 2 * margin, 258);
    {
        auto p = perfArea;
        auto left = p.removeFromLeft (540);
        p.removeFromLeft (16);
        paramArea = p;
        cueStrip.setBounds (paramArea.reduced (2));

        bankArea = left.removeFromTop (30);
        auto b = bankArea;
        b.removeFromLeft (58); // "BANK"
        for (auto& button : bankButtons)
        {
            button.setBounds (b.removeFromLeft (40).reduced (0, 1));
            b.removeFromLeft (4);
        }
        keyModeBox.setBounds (b.removeFromRight (132).reduced (0, 2));
        b.removeFromRight (6);
        fullLevelButton.setBounds (b.removeFromRight (104).reduced (0, 1));
        left.removeFromTop (4);
        perfRowArea = left.removeFromTop (26);
        {
            auto pr = perfRowArea;
            repeatBox.setBounds (pr.removeFromLeft (170).reduced (0, 1));
            pr.removeFromLeft (8);
            levelsBox.setBounds (pr.removeFromLeft (200).reduced (0, 1));
        }
        left.removeFromTop (4);
        padArea = left;
        pads.setBounds (padArea);

        // MORE: every cue setting, over the bottom zone (dark: pitch/time/envelope; ivory: the rest).
        moreArea = perfArea;
        auto m = moreArea.reduced (8);
        moreDarkArea = m.removeFromLeft (560);
        auto dark = moreDarkArea.reduced (12, 10);
        contextBar.setBounds (dark.removeFromTop (146));
        dark.removeFromTop (8);
        layerButton.setBounds (dark.removeFromTop (24).removeFromLeft (220));
        closeMoreButton.setBounds (dark.removeFromBottom (28).removeFromRight (110));
        m.removeFromLeft (16);
        cuePanel.setBounds (m);

        // FX: over the cue controls, pads stay playable.
        fxArea = paramArea;
        auto f = fxArea.reduced (14, 12);
        f.removeFromTop (24);
        meterArea = f.removeFromRight (34).reduced (2, 4);
        f.removeFromRight (12);
        auto knobs = f.removeFromTop (110);
        const int cell = knobs.getWidth() / 5;
        for (auto* k : fxKnobs())
        {
            auto c = knobs.removeFromLeft (cell);
            k->slider.setBounds (c.removeFromTop (64).withSizeKeepingCentre (60, 60));
            k->textArea = c;
        }
        f.removeFromTop (6);
        globalTextArea = f.removeFromLeft (150);
        const int kw = 110;
        globalPitchKnob.setBounds (f.removeFromLeft (kw).withSizeKeepingCentre (90, juce::jmin (f.getHeight(), 96)));
        globalFineKnob.setBounds (f.removeFromLeft (kw).withSizeKeepingCentre (90, juce::jmin (f.getHeight(), 96)));
    }

    // Status bar: measured values, hints, FX. --------------------------------------------
    footerArea = juce::Rectangle<int> (margin, perfArea.getBottom() + 8, baseWidth - 2 * margin, baseHeight - perfArea.getBottom() - 14);
    fxButton.setBounds (footerArea.withLeft (footerArea.getRight() - 210).withWidth (60).reduced (0, 2));

    overlayChanged();
}

void SampleXEditor::overlayChanged()
{
    const bool overlay = smartCutPanel.isOpen() || heritagePanel.isOpen() || exportPanel.isOpen() || sourceDnaPanel.isOpen();
    auto w = waveArea;
    if (overlay)
        w.setBottom (overlayArea.getY() - 8);
    if (flipOpen)
        w.setRight (flipArea.getX() - 10);
    waveform.setBounds (w);
    flipPanel.setVisible (flipOpen);

    pads.setVisible (! moreOpen);
    for (auto& b : bankButtons)
        b.setVisible (! moreOpen);
    keyModeBox.setVisible (! moreOpen);
    fullLevelButton.setVisible (! moreOpen);
    repeatBox.setVisible (! moreOpen);
    levelsBox.setVisible (! moreOpen);
    cueStrip.setVisible (! moreOpen && ! fxOpen);
    for (auto* c : { static_cast<juce::Component*> (&cuePanel), static_cast<juce::Component*> (&contextBar),
                     static_cast<juce::Component*> (&layerButton), static_cast<juce::Component*> (&closeMoreButton) })
        c->setVisible (moreOpen);

    const bool fxShown = fxOpen && ! moreOpen;
    for (auto* k : fxKnobs())
        k->slider.setVisible (fxShown);
    globalPitchKnob.setVisible (fxShown);
    globalFineKnob.setVisible (fxShown);

    flipButton.setToggleState (flipOpen, juce::dontSendNotification);
    fxButton.setToggleState (fxOpen, juce::dontSendNotification);
    cueStrip.setMoreOpen (moreOpen);
    content.repaint();
}

void SampleXEditor::closeWaveOverlays (juce::Component* keep)
{
    if (keep != &smartCutPanel) smartCutPanel.close();
    if (keep != &heritagePanel) heritagePanel.close();
    if (keep != &exportPanel) exportPanel.close();
    if (keep != &sourceDnaPanel) sourceDnaPanel.close();
}

void SampleXEditor::toggleSourceDna()
{
    if (sourceDnaPanel.isOpen())
    {
        sourceDnaPanel.close();
        return;
    }
    closeWaveOverlays (&sourceDnaPanel);
    inputButton.setToggleState (true, juce::dontSendNotification);
    sourceDnaPanel.open();
    overlayChanged();
}

void SampleXEditor::toggleFlip()
{
    flipOpen = ! flipOpen;
    overlayChanged();
}

void SampleXEditor::toggleFx()
{
    fxOpen = ! fxOpen;
    if (fxOpen)
        moreOpen = false;
    overlayChanged();
}

void SampleXEditor::toggleMore()
{
    moreOpen = ! moreOpen;
    if (moreOpen)
        fxOpen = false;
    overlayChanged();
    refreshControls();
}

void SampleXEditor::resampleSelectedCue()
{
    const auto id = processor.getSelectedCue();
    if (processor.getCues().find (id) == nullptr)
    {
        resampleStatus = "Select a cue to resample.";
        content.repaint (footerArea);
        return;
    }
    const auto file = processor.resampleCue (id);
    resampleStatus = file.existsAsFile() ? "Resampled into " + file.getFileName() + " (new sample, original kept)."
                                         : juce::String ("Resampling failed.");
    content.repaint (footerArea);
}

//==============================================================================
void SampleXEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::chassisIvory);
}

void SampleXEditor::drawWordmark (juce::Graphics& g, juce::Rectangle<float> area)
{
    // Geometric copper X (own design, no font glyph), "SAMPLEX", "BY MZO BEATZ".
    const auto x = juce::Rectangle<float> (area.getX() + 2.0f, area.getY() + 8.0f, 44.0f, 38.0f);
    juce::Path p;
    p.startNewSubPath (x.getX(), x.getY());
    p.lineTo (x.getRight(), x.getBottom());
    p.startNewSubPath (x.getRight(), x.getY());
    p.lineTo (x.getX(), x.getBottom());
    g.setColour (theme::brandCopper);
    g.strokePath (p, juce::PathStrokeType (9.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    g.setColour (theme::ledAmber.withAlpha (0.45f));
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

    auto text = area.withTrimmedLeft (62.0f);
    g.setColour (theme::textGraphite);
    g.setFont (theme::heading (38.0f));
    g.drawText ("SAMPLEX", text.withHeight (38.0f).withY (area.getY() + 2.0f), juce::Justification::centredLeft);
    g.setColour (theme::textMuted);
    g.setFont (theme::label (13.0f));
    g.drawText ("B Y   M Z O   B E A T Z", text.withHeight (16.0f).withY (area.getY() + 38.0f), juce::Justification::centredLeft);
}

void SampleXEditor::drawStatusDisplay (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto f = r.toFloat();
    g.setColour (theme::chassisEdge.darker (0.4f));
    g.fillRoundedRectangle (f.expanded (2.0f), 8.0f);
    g.setColour (theme::displayLcd);
    g.fillRoundedRectangle (f, 7.0f);

    auto d = r.reduced (12, 6);
    d.removeFromTop (26);
    // Tags: only what was actually found (analysis) or measured (file).
    juce::StringArray tags;
    if (const auto* slot = processor.getActiveSlot(); slot != nullptr && slot->asset != nullptr)
    {
        if (const auto& a = flipPanel.getAnalysis())
        {
            tags.add (a->drumLoop ? "Drum loop" : "Sample");
            if (a->bpm > 0.0)
                tags.add (juce::String (a->bpm, 1) + " BPM");
            if (a->keyConfidence > 0.2f)
                tags.add (core::keyName (a->keyRoot, a->minor));
        }
        else
            tags.add (slot->asset->isComplete() ? "Analysing" : "Loading");
        tags.add (slot->asset->numChannels() == 1 ? "Mono" : "Stereo");
        tags.add (juce::String (static_cast<double> (slot->asset->lengthInFrames()) / slot->asset->sampleRate(), 2) + " s");
    }
    else
        tags.add ("Drop a sample anywhere, or LOAD");

    g.setFont (theme::label (14.0f, false));
    g.setColour (theme::textOnDarkMuted);
    g.drawText (tags.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 ")), d.withWidth (d.getWidth() - 80), juce::Justification::centredLeft, true);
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
        const auto f = inputArea.toFloat();
        g.setColour (theme::chassisShade);
        g.fillRoundedRectangle (f, 7.0f);
        g.setColour (theme::chassisEdge);
        g.drawRoundedRectangle (f.reduced (0.5f), 7.0f, 1.0f);
        g.setColour (theme::textMuted);
        g.setFont (theme::label (12.0f));
        g.drawText ("SAMPLE INPUT", inputArea.reduced (12, 5).withHeight (14), juce::Justification::centredLeft);
    }

    // Dark panel.
    const auto wp = wavePanel.toFloat();
    g.setColour (theme::chassisEdge.darker (0.45f));
    g.fillRoundedRectangle (wp.expanded (3.0f), 10.0f);
    g.setColour (theme::panelGraphite);
    g.fillRoundedRectangle (wp, 8.0f);

    // Toolbar text: what plays and at which tempo.
    {
        auto t = toolbarArea.withTrimmedLeft (playButton.getRight() - toolbarArea.getX() + 12);
        t.setRight (holdBox.getX() - 10);
        g.setFont (theme::label (14.0f));
        g.setColour (theme::textOnDark);
        const auto host = processor.getHostTempo();
        juce::String text = processor.isPreviewing() ? "PLAYING SOURCE" : "SOURCE";
        g.drawText (text, t.removeFromLeft (150), juce::Justification::centredLeft);
        g.setColour (theme::ledAmber);
        if (host > 0.0)
            g.drawText ("HOST " + juce::String (host, 1) + " BPM", t.removeFromLeft (150), juce::Justification::centredLeft);
        if (const auto& a = flipPanel.getAnalysis(); a.has_value() && a->bpm > 0.0)
        {
            g.setColour (theme::textOnDarkMuted);
            g.drawText ("SAMPLE " + juce::String (a->bpm, 1) + " BPM", t.removeFromLeft (170), juce::Justification::centredLeft);
        }
    }

    // Info row: start / end of the selection or the selected cue, its pad and length.
    {
        const auto* slot = processor.getActiveSlot();
        const double rate = slot != nullptr && slot->asset != nullptr ? slot->asset->sampleRate() : 0.0;
        std::optional<core::SourceRange> range = waveform.getSelection();
        const auto* cue = processor.getCues().find (processor.getSelectedCue());
        if (! range && cue != nullptr && cue->source == processor.getActiveSourceId())
            range = cue->range;
        auto r = infoRow;
        g.setFont (theme::value (12.5f));
        if (range && rate > 0.0)
        {
            const auto fmt = [rate] (core::SamplePosition pos) { return juce::String (static_cast<double> (pos) / rate, 3) + " s"; };
            g.setColour (theme::textOnDarkMuted);
            g.drawText ("START " + fmt (range->start), r.removeFromLeft (180), juce::Justification::centredLeft);
            g.drawText ("END " + fmt (range->end), r.removeFromLeft (180), juce::Justification::centredLeft);
            juce::String right;
            if (cue != nullptr && ! waveform.getSelection())
                right << "CUE " << CueStrip::padName (cue->playback.midiNote) << juce::String::fromUTF8 (" \xc2\xb7 ");
            right << "LENGTH " << fmt (range->length());
            if (const auto& a = flipPanel.getAnalysis(); a.has_value() && a->bpm > 0.0)
            {
                const double beats = static_cast<double> (range->length()) / rate * a->bpm / 60.0;
                right << juce::String::fromUTF8 (" \xc2\xb7 ") << juce::String (beats, 2) << " BEATS";
            }
            g.setColour (theme::ledAmber);
            g.drawText (right, r, juce::Justification::centredRight);
        }
        else
        {
            g.setColour (theme::textOnDarkMuted);
            g.drawText ("Drag to select, then SET CUE (Enter), or hold the waveform and press a key or pad.", r, juce::Justification::centredLeft);
        }
    }

    // Bottom zone.
    if (! moreOpen)
    {
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (17.0f));
        g.drawText ("BANK", bankArea.withWidth (56), juce::Justification::centredLeft);
        if (processor.getSixteenLevels() != SampleXProcessor::SixteenLevels::off)
        {
            g.setColour (theme::brandCopper);
            g.setFont (theme::label (12.0f, false));
            const auto* c = processor.getCues().find (processor.getSixteenLevelsCue());
            g.drawText ("Cue " + juce::String (c != nullptr ? (juce::int64) c->id.value : 0) + " on bank "
                            + juce::String::charToString (static_cast<juce::juce_wchar> ('A' + processor.getSixteenLevelsBank())),
                        perfRowArea.withTrimmedLeft (382), juce::Justification::centredLeft, true);
        }
    }

    const auto inset = [&g] (juce::Rectangle<int> r, juce::Colour fill)
    {
        const auto f = r.toFloat();
        g.setColour (fill);
        g.fillRoundedRectangle (f, 8.0f);
        g.setColour (theme::chassisEdge);
        g.drawRoundedRectangle (f.reduced (0.5f), 8.0f, 1.0f);
    };

    if (moreOpen)
    {
        inset (moreArea, theme::chassisShade);
        const auto d = moreDarkArea.toFloat();
        g.setColour (theme::panelGraphite);
        g.fillRoundedRectangle (d, 7.0f);
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (12.5f, false));
        g.drawFittedText ("Pitch, fine and time mode; envelope A D S R. Machine details: HERITAGE above.",
                          moreDarkArea.reduced (12, 10).withTrimmedTop (186).withTrimmedRight (120), juce::Justification::topLeft, 2);
    }
    else if (fxOpen)
    {
        inset (fxArea, theme::chassisShade);
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (16.0f));
        g.drawText ("OUTPUT FX", fxArea.reduced (14, 8).withHeight (20), juce::Justification::centredLeft);
        g.setColour (theme::textMuted);
        g.setFont (theme::label (12.5f, false));
        g.drawText ("after the cues, on the sum", fxArea.reduced (14, 8).withHeight (20).withTrimmedLeft (110), juce::Justification::centredLeft);
        for (auto* k : fxKnobs())
        {
            auto t = k->textArea;
            g.setColour (theme::textGraphite);
            g.setFont (theme::label (13.5f));
            g.drawText (k->line1 + " " + k->line2, t.removeFromTop (18), juce::Justification::centred);
            g.setColour (theme::textMuted);
            g.setFont (theme::value (12.0f));
            g.drawText (k->slider.getTextFromValue (k->slider.getValue()), t.removeFromTop (16), juce::Justification::centred);
        }
        auto gt = globalTextArea;
        g.setColour (theme::textGraphite);
        g.setFont (theme::label (14.0f));
        g.drawText ("GLOBAL PITCH / FINE", gt.removeFromTop (22), juce::Justification::centredLeft);
        g.setColour (theme::textMuted);
        g.setFont (theme::label (12.0f, false));
        g.drawFittedText ("All pads together. Tape cues change speed, elastic and sync cues keep their length.", gt, juce::Justification::topLeft, 4);
        auto m = meterArea;
        drawMeter (g, m.removeFromLeft (m.getWidth() / 2 - 1), meterL, holdL);
        m.removeFromLeft (2);
        drawMeter (g, m, meterR, holdR);
    }
    else
        inset (paramArea, theme::chassisShade);

    // Status bar: measured values only (docs/DESIGN_SYSTEM.md), then hints, then FX / master.
    {
        const auto f = footerArea.toFloat();
        g.setColour (theme::panelGraphite);
        g.fillRoundedRectangle (f, 5.0f);
        auto r = footerArea.reduced (12, 0);
        const auto rate = processor.getSampleRate();
        const auto mb = static_cast<double> (processor.getSampleMemoryBytes()) / (1024.0 * 1024.0);
        const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
        juce::String left = (rate > 0.0 ? juce::String (rate / 1000.0, 1) + " kHz" : juce::String ("-- kHz")) + dot
                          + juce::String (processor.getSoundingVoices()) + "/128 VOICES" + dot
                          + "CPU " + juce::String (processor.getCpuLoad() * 100.0f, 1) + "%" + dot
                          + juce::String (mb, mb < 10.0 ? 1 : 0) + " MB";
        const auto& media = processor.getMediaDna();
        if (media.isActive())
            left << dot << "INPUT " << juce::String (core::media::info (media.type).name).toUpperCase()
                 << (processor.isMediaRendering() ? " (RENDERING)" : processor.getMediaCompare() ? " (A/B: ORIGINAL)" : "");
        g.setFont (theme::label (12.5f));
        g.setColour (theme::textOnDark);
        const int lw = juce::GlyphArrangement::getStringWidthInt (theme::label (12.5f), left) + 24;
        g.drawText (left, r.removeFromLeft (lw), juce::Justification::centredLeft);

        auto right = r.removeFromRight (140);
        g.setColour (theme::ledAmber);
        g.drawText ("MASTER " + juce::String (processor.outputGain->get(), 1) + " dB", right, juce::Justification::centredRight);
        r.removeFromRight (70); // FX button
        g.setColour (theme::textOnDarkMuted);
        g.setFont (theme::label (12.0f, false));
        if (mappingShown.isNotEmpty())
            g.setColour (theme::ledAmber);
        const auto stems = processor.getStemStatus();
        juce::String text = mappingShown.isNotEmpty() ? mappingShown : resampleStatus.isNotEmpty() ? resampleStatus : lastInfo;
        if (stems.running)
        {
            g.setColour (theme::ledAmber);
            text = "STEMS " + juce::String (juce::roundToInt (stems.progress * 100.0f)) + " %  (separating on this computer; click STOP to cancel)";
        }
        else if (stems.message.isNotEmpty() && juce::Time::getMillisecondCounter() - stems.messageTime < 20000 && mappingShown.isEmpty())
        {
            g.setColour (stems.failed ? theme::ledAmber : theme::ledSage);
            text = stems.message;
        }
        g.drawText (text, r, juce::Justification::centredLeft, true);
    }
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

    if (key == juce::KeyPress::escapeKey && sourceDnaPanel.isOpen())
    {
        sourceDnaPanel.close();
        return true;
    }

    if (key == juce::KeyPress::escapeKey && (moreOpen || fxOpen))
    {
        moreOpen = fxOpen = false;
        overlayChanged();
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

    closeWaveOverlays (&smartCutPanel);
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

    closeWaveOverlays (&heritagePanel);
    heritageToolButton.setToggleState (true, juce::dontSendNotification);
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

    closeWaveOverlays (&exportPanel);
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
    waveform.setAnalysis (flipPanel.getAnalysis());
    if (processor.takeCreatedByHold().isValid())
        waveform.holdCreated();
    {
        const auto [msg, when] = processor.getMappingMessage();
        const bool recent = msg.isNotEmpty() && juce::Time::getMillisecondCounter() - when < 6000;
        const auto shown = recent ? msg : juce::String();
        if (shown != mappingShown)
        {
            mappingShown = shown;
            content.repaint (footerArea);
        }
    }
    if (sourceDnaPanel.isOpen())
        sourceDnaPanel.repaint(); // rendering state
    {
        const auto stems = processor.getStemStatus();
        const auto label = stems.running ? juce::String ("STOP ") + juce::String (juce::roundToInt (stems.progress * 100.0f)) + " %" : juce::String ("STEMS");
        if (stemsButton.getButtonText() != label)
            stemsButton.setButtonText (label);
        if (stems.running || juce::Time::getMillisecondCounter() - stems.messageTime < 21000)
            content.repaint (footerArea);
        if (stems.serial != shownStemSerial)
        {
            shownStemSerial = stems.serial;
            if (stems.failed)
                showStemProblem (stems.message);
        }
    }
    content.repaint (infoRow);
    smartCutPanel.poll();
    {
        const bool hadAnalysis = flipPanel.getAnalysis().has_value();
        flipPanel.poll();
        if (hadAnalysis != flipPanel.getAnalysis().has_value())
        {
            content.repaint (displayArea);
            content.repaint (toolbarArea);
            waveform.setAnalysis (flipPanel.getAnalysis());
        }
        if (const auto& a = flipPanel.getAnalysis(); a.has_value() && a->bpm > 0.0)
            processor.setRepeatFallbackBpm (a->bpm);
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
    if (fxOpen)
        content.repaint (meterArea.expanded (2));
    content.repaint (footerArea);
}

void SampleXEditor::refreshControls()
{
    lastRevision = processor.getRevision();
    lastInfo = describeSource();
    cuePanel.refresh();
    contextBar.refresh();
    cueStrip.refresh();
    sourceDnaPanel.refresh();
    heritagePanel.refresh();
    {
        const auto& media = processor.getMediaDna();
        inputButton.setButtonText (juce::String (core::media::info (media.type).name).toUpperCase());
        abButton.setEnabled (media.isActive());
        abButton.setToggleState (processor.getMediaCompare(), juce::dontSendNotification);
    }
    fullLevelButton.setToggleState (processor.getFullLevel(), juce::dontSendNotification);
    repeatBox.setSelectedId (processor.getNoteRepeat() ? processor.getNoteRepeatRate() + 2 : 1, juce::dontSendNotification);
    levelsBox.setSelectedId (static_cast<int> (processor.getSixteenLevels()) + 1, juce::dontSendNotification);
    pads.refresh();
    keyModeBox.setSelectedId (static_cast<int> (processor.getKeyMode()) + 1, juce::dontSendNotification);
    layerButton.setToggleState (processor.getLayerOnCollision(), juce::dontSendNotification);
    chopButton.setToggleState (processor.isLiveChopping(), juce::dontSendNotification);
    playButton.setToggleState (processor.isPreviewing(), juce::dontSendNotification);
    playButton.setButtonText (processor.isPreviewing() ? "STOP" : "PLAY");
    chopButton.setButtonText (processor.isLiveChopping() ? "STOP CHOP (" + juce::String (processor.getNumChopMarks()) + ")" : "LIVE CHOP");
    resampleButton.setEnabled (processor.getCues().find (processor.getSelectedCue()) != nullptr);
    heritageButton.setToggleState (theme::current() == theme::Edition::heritage, juce::dontSendNotification);
    midnightButton.setToggleState (theme::current() == theme::Edition::midnight, juce::dontSendNotification);
    layerButton.setColour (juce::ToggleButton::textColourId, theme::textOnDark);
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
        info << "   |   New cues go to the next free pad (A01 = C1, note 36).";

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

void SampleXEditor::showStemProblem (const juce::String& text)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Stems")
                                      .withMessage (text)
                                      .withButton ("OK", 1)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

} // namespace samplex
