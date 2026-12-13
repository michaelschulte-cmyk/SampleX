#include "PluginProcessor.h"

#include "samplex/core/SmartCut.h"
#include "PluginEditor.h"

namespace samplex
{

SampleXProcessor::SampleXProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    outputGain = new juce::AudioParameterFloat (juce::ParameterID { "output", 1 }, "Output",
                                                juce::NormalisableRange<float> (-48.0f, 6.0f, 0.1f, 2.0f), 0.0f,
                                                juce::AudioParameterFloatAttributes().withLabel ("dB"));
    addParameter (outputGain);
    globalPitch = new juce::AudioParameterFloat (juce::ParameterID { "globalPitch", 1 }, "Global Pitch",
                                                 juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
                                                 juce::AudioParameterFloatAttributes().withLabel ("st"));
    addParameter (globalPitch);
    globalFine = new juce::AudioParameterFloat (juce::ParameterID { "globalFine", 1 }, "Global Fine",
                                                juce::NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
                                                juce::AudioParameterFloatAttributes().withLabel ("ct"));
    addParameter (globalFine);

    const auto percent = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    fxTape = new juce::AudioParameterFloat (juce::ParameterID { "fxTape", 1 }, "Tape Saturation", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent);
    fxCrush = new juce::AudioParameterFloat (juce::ParameterID { "fxCrush", 1 }, "Bit Crush", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent);
    fxFilter = new juce::AudioParameterFloat (juce::ParameterID { "fxFilter", 1 }, "Filter (LP/HP)", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            if (v < -0.02f) return "LP " + juce::String (juce::roundToInt (MasterFx::lowpassCutoffFor (v))) + " Hz";
            if (v > 0.02f) return "HP " + juce::String (juce::roundToInt (MasterFx::highpassCutoffFor (v))) + " Hz";
            return juce::String ("Off");
        }));
    fxSpace = new juce::AudioParameterFloat (juce::ParameterID { "fxSpace", 1 }, "Space", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percent);
    for (auto* p : { fxTape, fxCrush, fxFilter, fxSpace })
        addParameter (p);

    rebuildInstrument();
    refreshStateCache();
    startTimerHz (30);
}

SampleXProcessor::~SampleXProcessor()
{
    stopTimer();
    sources.clear();
}

void SampleXProcessor::prepareToPlay (double sampleRate, int maxBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    voices.prepare (sampleRate);
    masterFx.prepare (currentSampleRate, maxBlock);
    gainSmoother.reset (currentSampleRate, 0.02);
    gainSmoother.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputGain->get(), -48.0f));
}

void SampleXProcessor::releaseResources() {}

bool SampleXProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SampleXProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto startTicks = juce::Time::getHighResolutionTicks();
    buffer.clear();

    const auto* snapshot = instrument.acquire();
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();
    auto* const* out = buffer.getArrayOfWritePointers();

    // Host tempo for sync cues (0 when the host gives none).
    if (auto* hostPlayHead = getPlayHead())
        if (const auto position = hostPlayHead->getPosition())
        {
            const auto bpm = position->getBpm().orFallback (0.0);
            voices.setTempo (bpm);
            hostTempo.store (bpm, std::memory_order_relaxed);
        }

    voices.setGlobalPitch (static_cast<double> (globalPitch->get()) + static_cast<double> (globalFine->get()) / 100.0);

    // Note-ons go through learn and live chop first: while armed, notes are captured, not played.
    auto handleNoteOn = [this, snapshot] (int channel, int note, float velocity)
    {
        NoteEvent ev { note, velocity, -1.0 };

        if (learnArmed.load (std::memory_order_relaxed))
        {
            audioToGui.push (ev);
            return;
        }

        if (chopArmed.load (std::memory_order_relaxed))
        {
            ev.chopPosition = voices.positionOf (internalChannel, chopNote);
            audioToGui.push (ev);
            return;
        }

        voices.noteOn (snapshot, channel, note, fullLevel.load (std::memory_order_relaxed) ? 1.0f : velocity);
        audioToGui.push (ev); // pad lights
    };

    // Events from the GUI apply at the start of the block.
    bool startedChop = false, startedPreview = false;

    for (GuiEvent ev; guiToAudio.pop (ev);)
    {
        switch (ev.type)
        {
            case GuiEvent::Type::noteOn:  handleNoteOn (padChannel, ev.note, ev.velocity); break;
            case GuiEvent::Type::noteOff:
                voices.noteOff (padChannel, ev.note);
                audioToGui.push ({ ev.note, 0.0f, -1.0 });
                break;
            case GuiEvent::Type::chopStart:
                if (snapshot != nullptr && snapshot->hasAudition)
                    voices.trigger (snapshot, snapshot->audition, internalChannel, chopNote, 1.0f);
                startedChop = true;
                break;
            case GuiEvent::Type::chopStop: voices.noteOff (internalChannel, chopNote); break;
            case GuiEvent::Type::previewStart:
                voices.noteOff (internalChannel, previewNote);
                if (snapshot != nullptr && snapshot->hasAudition)
                    voices.trigger (snapshot, snapshot->audition, internalChannel, previewNote, 0.9f);
                startedPreview = true;
                break;
            case GuiEvent::Type::previewStop: voices.noteOff (internalChannel, previewNote); break;
        }
    }

    // Sample-accurate: render up to each MIDI event, then apply it.
    int rendered = 0;
    float* offsetPtrs[2] {};

    auto renderUpTo = [&] (int end)
    {
        if (end <= rendered)
            return;

        for (int ch = 0; ch < numChannels; ++ch)
            offsetPtrs[ch] = out[ch] + rendered;

        voices.render (snapshot, offsetPtrs, numChannels, end - rendered);
        rendered = end;
    };

    for (const auto meta : midi)
    {
        renderUpTo (juce::jlimit (0, numSamples, meta.samplePosition));
        const auto msg = meta.getMessage();

        if (msg.isNoteOn())
            handleNoteOn (msg.getChannel(), msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff())
        {
            voices.noteOff (msg.getChannel(), msg.getNoteNumber());
            audioToGui.push ({ msg.getNoteNumber(), 0.0f, -1.0 });
        }
        else if (msg.isSustainPedalOn())
            voices.sustainPedal (msg.getChannel(), true);
        else if (msg.isSustainPedalOff())
            voices.sustainPedal (msg.getChannel(), false);
        else if (msg.isAllSoundOff() || msg.isResetAllControllers())
            voices.panic();
        else if (msg.isAllNotesOff())
            voices.allNotesOff();
    }

    renderUpTo (numSamples);
    masterFx.process (buffer, numChannels, numSamples, { fxTape->get(), fxCrush->get(), fxFilter->get(), fxSpace->get() });

    // Output gain (smoothed), meters, status.
    gainSmoother.setTargetValue (juce::Decibels::decibelsToGain (outputGain->get(), -48.0f));

    if (gainSmoother.isSmoothing())
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float gain = gainSmoother.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
                out[ch][i] *= gain;
        }
    }
    else if (std::abs (gainSmoother.getTargetValue() - 1.0f) > 1e-6f)
    {
        buffer.applyGain (0, numSamples, gainSmoother.getTargetValue());
    }

    recorder.process (buffer.getArrayOfReadPointers(), numChannels, numSamples);

    if (numChannels > 0 && numSamples > 0)
    {
        const float l = buffer.getMagnitude (0, 0, numSamples);
        const float r = numChannels > 1 ? buffer.getMagnitude (1, 0, numSamples) : l;
        if (l > peakL.load (std::memory_order_relaxed)) peakL.store (l, std::memory_order_relaxed);
        if (r > peakR.load (std::memory_order_relaxed)) peakR.store (r, std::memory_order_relaxed);

        const double elapsed = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks);
        const auto load = static_cast<float> (elapsed / (numSamples / currentSampleRate));
        cpuLoad.store (cpuLoad.load (std::memory_order_relaxed) * 0.9f + load * 0.1f, std::memory_order_relaxed);
    }

    soundingVoices.store (voices.numSoundingVoices(), std::memory_order_relaxed);
    chopPlayhead.store (voices.positionOf (internalChannel, chopNote));

    previewPlayhead.store (voices.positionOf (internalChannel, previewNote));
    if (startedPreview)
        previewStarted.store (true);
    if (startedChop)
        chopStarted.store (true); // after the playhead, so the GUI never sees "started" with a stale playhead
    instrument.release();
    midi.clear();
}

juce::AudioProcessorEditor* SampleXProcessor::createEditor()
{
    return new SampleXEditor (*this);
}

//==============================================================================
void SampleXProcessor::loadFile (const juce::File& file)
{
    const auto id = sources.addSource (file);

    if (id.isValid())
        setActiveSource (id);

    refreshStateCache();
}

void SampleXProcessor::relinkActiveSource (const juce::File& file)
{
    sources.relink (activeSource, file);
    rebuildInstrument();
    refreshStateCache();
}

void SampleXProcessor::setActiveSource (core::AssetId id)
{
    activeSource = id;
    selectedCue = {};
    rebuildInstrument();
    ++revision;
}

void SampleXProcessor::rebuildInstrument()
{
    auto snap = std::make_shared<core::InstrumentSnapshot>();

    for (const auto& ref : sources.getRefs())
        if (const auto* slot = sources.find (ref.id); slot != nullptr && slot->asset != nullptr)
            snap->sources.push_back ({ ref.id, slot->asset });

    bool activeHasCues = false;
    std::vector<core::CueId> heritageCues;

    // Heritage: a cue with a ready print plays the print (record stage done offline); until
    // then it plays dry. Positions and loops are mapped into print frames.
    const auto playable = [this, &snap, &heritageCues] (const core::Cue& c) -> core::PlayableCue
    {
        core::PlayableCue pc;
        pc.id = c.id;
        pc.source = c.source;
        pc.range = c.range;
        pc.playback = c.playback;

        if (! c.playback.heritage.isActive())
            return pc;

        heritageCues.push_back (c.id);
        const auto* slot = sources.find (c.source);

        if (slot == nullptr)
            return pc;

        const auto* print = heritagePrinter.get (c.id, slot->asset, c.range, c.playback.heritage);

        if (print == nullptr)
            return pc;

        if (snap->findAsset (print->asset->id()) == nullptr)
            snap->sources.push_back ({ print->asset->id(), print->asset });

        const double fps = print->framesPerSourceFrame;
        const auto toPrint = [&] (std::int64_t pos)
        {
            return pos < 0 ? std::int64_t { -1 } : static_cast<std::int64_t> (std::llround (static_cast<double> (pos - c.range.start) * fps));
        };

        pc.source = print->asset->id();
        pc.range = { 0, print->asset->lengthInFrames() };
        pc.playback.loopStart = toPrint (c.playback.loopStart);
        pc.playback.loopEnd = toPrint (c.playback.loopEnd);
        pc.heritagePrint = true;
        pc.displaySource = c.source;
        pc.displayOffset = static_cast<double> (c.range.start);
        pc.displayScale = 1.0 / fps;
        return pc;
    };

    for (const auto& c : cues.cues())
    {
        if (snap->findAsset (c.source) == nullptr)
            continue; // source missing or still opening: the cue becomes playable on the next rebuild

        snap->cues.push_back (playable (c));
        activeHasCues = activeHasCues || c.source == activeSource;
    }

    snap->rebuildNoteMap();

    if (const auto* asset = snap->findAsset (activeSource))
    {
        snap->hasAudition = true;
        snap->audition.source = activeSource;
        snap->audition.range = { 0, asset->lengthInFrames() };

        // Until the active source has cues, every note plays the whole file (quick audition).
        if (! activeHasCues)
        {
            snap->hasFallback = true;
            snap->fallback = snap->audition;
        }
    }

    snap->keyMode = keyMode;

    if (const auto* c = cues.find (chromaticCue); c != nullptr && snap->findAsset (c->source) != nullptr)
    {
        snap->hasChromatic = true;
        snap->chromatic = playable (*c);
    }

    heritagePrinter.retain (heritageCues);
    lastSnapshot = snap;
    instrument.publish (std::move (snap));
}

//==============================================================================
void SampleXProcessor::commitCueChange (core::CueCollection before, const char* description)
{
    history.commit (std::move (before), description);
    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

std::optional<core::CueId> SampleXProcessor::addCue (core::SourceRange range)
{
    endCueEditGesture();

    auto before = cues;
    const auto id = cues.addCue (activeSource, range.start, range.end, sources.lengthOf (activeSource));

    if (id)
    {
        commitCueChange (std::move (before), "Add cue");
        selectedCue = *id;
    }

    return id;
}

bool SampleXProcessor::deleteCue (core::CueId id)
{
    endCueEditGesture();

    auto before = cues;

    if (! cues.removeCue (id))
        return false;

    if (selectedCue == id)
        selectedCue = {};

    commitCueChange (std::move (before), "Delete cue");
    return true;
}

bool SampleXProcessor::toggleCueLock (core::CueId id)
{
    endCueEditGesture();

    const auto* cue = cues.find (id);

    if (cue == nullptr)
        return false;

    auto before = cues;
    const bool lock = ! cue->locked;
    cues.setLocked (id, lock);
    commitCueChange (std::move (before), lock ? "Lock cue" : "Unlock cue");
    return true;
}

bool SampleXProcessor::setCuePlayback (core::CueId id, const core::CuePlayback& playback)
{
    const auto* cue = cues.find (id);

    if (cue == nullptr || cue->playback == playback)
        return false;

    auto before = cues;

    if (! cues.setPlayback (id, playback))
        return false;

    if (gestureBefore)
    {
        rebuildInstrument(); // audible immediately, committed in endCueEditGesture()
        ++revision;
        return true;
    }

    commitCueChange (std::move (before), "Edit cue playback");
    return true;
}

bool SampleXProcessor::setCueRange (core::CueId id, core::SourceRange range)
{
    const auto* cue = cues.find (id);

    if (cue == nullptr || cue->locked || (cue->range.start == range.start && cue->range.end == range.end))
        return false;

    auto before = cues;
    const auto old = cue->range;
    auto pb = cue->playback;

    if (! cues.setRange (id, range.start, range.end, sources.lengthOf (cue->source)))
        return false;

    // A move (same length) carries the loop points along.
    if (old.length() == range.length())
    {
        const auto delta = range.start - old.start;
        if (pb.loopStart >= 0) pb.loopStart += delta;
        if (pb.loopEnd >= 0) pb.loopEnd += delta;
        cues.setPlayback (id, pb);
    }

    if (gestureBefore)
    {
        rebuildInstrument();
        ++revision;
        return true;
    }

    commitCueChange (std::move (before), "Move cue");
    return true;
}

void SampleXProcessor::beginCueEditGesture()
{
    if (! gestureBefore)
        gestureBefore = cues;
}

void SampleXProcessor::endCueEditGesture()
{
    if (! gestureBefore)
        return;

    auto before = std::move (*gestureBefore);
    gestureBefore.reset();

    if (! (before == cues))
        commitCueChange (std::move (before), "Edit cue");
}

bool SampleXProcessor::undo()
{
    endCueEditGesture();

    auto restored = history.undo (cues);

    if (! restored)
        return false;

    cues = std::move (*restored);

    if (cues.find (selectedCue) == nullptr)
        selectedCue = {};

    rebuildInstrument();
    ++revision;
    refreshStateCache();
    return true;
}

bool SampleXProcessor::redo()
{
    endCueEditGesture();

    auto restored = history.redo (cues);

    if (! restored)
        return false;

    cues = std::move (*restored);

    if (cues.find (selectedCue) == nullptr)
        selectedCue = {};

    rebuildInstrument();
    ++revision;
    refreshStateCache();
    return true;
}

//==============================================================================
bool SampleXProcessor::takeNoteFromOthers (core::CueId keep, int note)
{
    bool changed = false;

    if (layerOnCollision || note < 0)
        return false;

    for (const auto& c : cues.cues())
        if (c.id != keep && c.playback.midiNote == note && ! c.locked)
        {
            auto pb = c.playback;
            pb.midiNote = -1;
            changed = cues.setPlayback (c.id, pb) || changed;
        }

    return changed;
}

bool SampleXProcessor::assignNote (core::CueId id, int note)
{
    endCueEditGesture();
    const auto* cue = cues.find (id);

    if (cue == nullptr || cue->locked || note < -1 || note > 127)
        return false;

    auto before = cues;
    auto pb = cue->playback;
    pb.midiNote = note;
    bool changed = cues.setPlayback (id, pb) && ! (pb == before.find (id)->playback);
    changed = takeNoteFromOthers (id, note) || changed;

    if (! changed)
        return false;

    commitCueChange (std::move (before), "Map note");
    return true;
}

std::optional<core::CueId> SampleXProcessor::addCueOnNote (core::SourceRange range, int note)
{
    endCueEditGesture();
    auto before = cues;
    const auto id = cues.addCue (activeSource, range.start, range.end, sources.lengthOf (activeSource));

    if (! id)
        return std::nullopt;

    auto pb = cues.find (*id)->playback;
    pb.midiNote = note;
    cues.setPlayback (*id, pb);
    takeNoteFromOthers (*id, note);
    selectedCue = *id;
    commitCueChange (std::move (before), "Add cue to pad");
    return id;
}

void SampleXProcessor::armLearn (core::CueId id)
{
    learnTarget = cues.find (id) != nullptr ? id : core::CueId {};
    learnArmed.store (learnTarget.isValid());
    ++revision;
}

juce::File SampleXProcessor::getExportFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SampleX Exports");
}

bool SampleXProcessor::startRecording()
{
    const auto name = "SampleX take " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".wav";
    const bool ok = recorder.start (getExportFolder().getChildFile ("Recordings").getChildFile (name), currentSampleRate);
    ++revision;
    return ok;
}

void SampleXProcessor::stopRecording()
{
    recorder.stop();
    ++revision;
}

juce::AudioBuffer<float> SampleXProcessor::bounceCue (core::CueId id, double seconds, double& sampleRate) const
{
    sampleRate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    if (lastSnapshot == nullptr)
        return {};

    const core::PlayableCue* cue = nullptr;
    for (const auto& c : lastSnapshot->cues)
        if (c.id == id)
            cue = &c;
    if (cue == nullptr)
        return {};

    auto engine = std::make_unique<core::VoiceEngine>();
    engine->prepare (sampleRate);
    engine->setTempo (getHostTempo());
    engine->setGlobalPitch (static_cast<double> (globalPitch->get()) + static_cast<double> (globalFine->get()) / 100.0);

    constexpr int block = 512, note = 60;
    const auto maxFrames = static_cast<int> (std::min (seconds, 600.0) * sampleRate);
    const bool loops = cue->playback.mode == core::PlayMode::loopHold || cue->playback.mode == core::PlayMode::loopToggle;

    // One pass (or the whole time for looping cues).
    std::vector<float> left, right;
    juce::AudioBuffer<float> chunk (2, block);
    engine->trigger (lastSnapshot.get(), *cue, 0, note, 1.0f);
    bool released = false;
    for (int rendered = 0; rendered < maxFrames;)
    {
        chunk.clear();
        engine->render (lastSnapshot.get(), chunk.getArrayOfWritePointers(), 2, block);
        left.insert (left.end(), chunk.getReadPointer (0), chunk.getReadPointer (0) + block);
        right.insert (right.end(), chunk.getReadPointer (1), chunk.getReadPointer (1) + block);
        rendered += block;
        if (loops && ! released && rendered >= maxFrames - static_cast<int> (sampleRate * 0.05))
        {
            engine->noteOff (0, note);
            released = true;
        }
        if (engine->numActiveSlots() == 0)
            break;
    }

    // Drop the silent tail of the last block, then repeat the pass up to the length.
    auto len = left.size();
    while (len > 0 && std::abs (left[len - 1]) < 1e-7f && std::abs (right[len - 1]) < 1e-7f)
        --len;
    if (len == 0)
        return {};
    const auto passes = loops ? 1 : std::max<size_t> (1, (static_cast<size_t> (maxFrames) + len - 1) / len);

    juce::AudioBuffer<float> out (2, static_cast<int> (len * passes));
    for (size_t k = 0; k < passes; ++k)
    {
        out.copyFrom (0, static_cast<int> (k * len), left.data(), static_cast<int> (len));
        out.copyFrom (1, static_cast<int> (k * len), right.data(), static_cast<int> (len));
    }

    // Master effects and output level, as heard.
    MasterFx fx;
    fx.prepare (sampleRate, out.getNumSamples());
    fx.process (out, 2, out.getNumSamples(), { fxTape->get(), fxCrush->get(), fxFilter->get(), fxSpace->get() });
    out.applyGain (juce::Decibels::decibelsToGain (outputGain->get(), -48.0f));
    return out;
}

void SampleXProcessor::startPreview()
{
    const auto* slot = getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr)
        return;
    previewing = true;
    previewStarted.store (false);
    guiToAudio.push ({ GuiEvent::Type::previewStart, 0, 0.0f });
    ++revision;
}

void SampleXProcessor::stopPreview()
{
    if (! previewing)
        return;
    previewing = false;
    guiToAudio.push ({ GuiEvent::Type::previewStop, 0, 0.0f });
    ++revision;
}

void SampleXProcessor::startLiveChop()
{
    const auto* slot = sources.find (activeSource);

    if (chopping || slot == nullptr || slot->asset == nullptr)
        return;

    armLearn ({});
    chopping = true;
    chopSource = activeSource;
    chopMarks.clear();
    chopStarted.store (false);
    chopPlayhead.store (-1.0);
    chopArmed.store (true);
    guiToAudio.push ({ GuiEvent::Type::chopStart, 0, 0.0f });
    ++revision;
}

void SampleXProcessor::stopLiveChop()
{
    if (! chopping)
        return;

    handleNoteEvents(); // take marks that are still queued
    guiToAudio.push ({ GuiEvent::Type::chopStop, 0, 0.0f });
    finishLiveChop();
}

void SampleXProcessor::finishLiveChop()
{
    chopping = false;
    chopArmed.store (false);
    ++revision;

    const auto len = sources.lengthOf (chopSource);
    auto marks = std::move (chopMarks);
    chopMarks.clear();

    if (marks.empty() || len <= 0)
        return;

    std::stable_sort (marks.begin(), marks.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    auto before = cues;
    core::CueId last;

    for (size_t i = 0; i < marks.size(); ++i)
    {
        const auto start = static_cast<core::SamplePosition> (std::llround (marks[i].first));
        const auto end = i + 1 < marks.size() ? static_cast<core::SamplePosition> (std::llround (marks[i + 1].first)) : len;
        const auto id = cues.addCue (chopSource, start, end, len);

        if (! id)
            continue; // zero-length slice (two notes on the same sample) or cue limit

        auto pb = cues.find (*id)->playback;
        pb.midiNote = marks[i].second;
        cues.setPlayback (*id, pb);
        takeNoteFromOthers (*id, marks[i].second); // a note pressed twice keeps its last slice
        last = *id;
    }

    if (last.isValid())
    {
        selectedCue = last;
        commitCueChange (std::move (before), "Live chop");
    }
}

//==============================================================================
core::SourceRange SampleXProcessor::smartCutRange (const SmartCutRequest& request) const
{
    const auto len = sources.lengthOf (activeSource);
    auto range = request.range.value_or (core::SourceRange { 0, len });
    range.start = juce::jlimit<core::SamplePosition> (0, len, range.start);
    range.end = juce::jlimit<core::SamplePosition> (range.start, len, range.end);
    return range;
}

std::vector<core::SamplePosition> SampleXProcessor::analyseSmartCut (const SmartCutRequest& request) const
{
    const auto* slot = getActiveSlot();

    if (slot == nullptr || slot->asset == nullptr || ! slot->asset->isComplete())
        return {};

    auto resolved = request;
    resolved.range = smartCutRange (request);
    if (resolved.bpm <= 0.0)
        resolved.bpm = getHostTempo();
    return computeSmartCut (*slot->asset, resolved);
}

std::vector<core::SamplePosition> SampleXProcessor::computeSmartCut (const core::AudioAsset& asset, const SmartCutRequest& request)
{
    const auto range = request.range.value_or (core::SourceRange { 0, asset.framesAvailable() });

    switch (request.mode)
    {
        case SmartCutMode::transients:
        {
            core::SmartCutSettings settings;
            settings.sensitivity = request.sensitivity;
            auto cuts = core::SmartCut::findOnsets (asset, range, settings);
            // A hit right at the range start is the start of the first slice, not a cut.
            cuts.erase (std::remove_if (cuts.begin(), cuts.end(), [&] (auto c) { return c - range.start < 64; }), cuts.end());
            return cuts;
        }
        case SmartCutMode::equal:
            return core::SmartCut::equalCuts (range, request.slices);
        case SmartCutMode::beats:
            return core::SmartCut::beatCuts (range, asset.sampleRate(), request.bpm > 0.0 ? request.bpm : 120.0, request.beats);
    }

    return {};
}

std::vector<core::SourceRange> SampleXProcessor::smartCutSlices (core::SourceRange range, const std::vector<core::SamplePosition>& cuts, bool skipSilent) const
{
    auto slices = core::SmartCut::cutsToRanges (range, cuts);
    const auto* slot = getActiveSlot();

    if (! skipSilent || slot == nullptr || slot->asset == nullptr)
        return slices;

    const auto& a = *slot->asset;
    const auto isSilent = [&a] (core::SourceRange r)
    {
        for (int c = 0; c < a.numChannels(); ++c)
            for (auto i = r.start; i < std::min (r.end, a.framesAvailable()); ++i)
                if (std::abs (a.channel (c)[i]) > 0.001f) // -60 dBFS
                    return false;
        return true;
    };

    slices.erase (std::remove_if (slices.begin(), slices.end(), isSilent), slices.end());
    return slices;
}

int SampleXProcessor::applySmartCut (core::SourceRange range, const std::vector<core::SamplePosition>& cuts, bool skipSilent)
{
    endCueEditGesture();

    const auto len = sources.lengthOf (activeSource);
    if (len <= 0 || range.isEmpty())
        return 0;

    auto before = cues;
    core::CueId first;
    int made = 0;

    for (const auto& r : smartCutSlices (range, cuts, skipSilent))
        if (const auto id = cues.addCue (activeSource, r.start, r.end, len))
        {
            if (! first.isValid())
                first = *id;
            ++made;
        }

    if (made > 0)
    {
        selectedCue = first;
        commitCueChange (std::move (before), "SmartCut");
    }

    return made;
}

int SampleXProcessor::applyFlip (const core::FlipResult& flip, int bank)
{
    endCueEditGesture();

    const auto len = sources.lengthOf (activeSource);
    if (len <= 0 || flip.cues.empty())
        return 0;

    bank = juce::jlimit (0, 3, bank);
    const int firstNote = 36 + bank * 16;
    auto before = cues;

    // Clear the bank: unlocked cues on its notes go. Locked cues stay on their pad and the
    // flip leaves that pad alone (lock the chops you like, generate again for the rest).
    std::vector<core::CueId> remove;
    std::array<bool, 16> lockedPad {};
    for (const auto& c : cues.cues())
        if (c.playback.midiNote >= firstNote && c.playback.midiNote < firstNote + 16)
        {
            if (c.locked)
                lockedPad[static_cast<size_t> (c.playback.midiNote - firstNote)] = true;
            else
                remove.push_back (c.id);
        }
    for (const auto id : remove)
        cues.removeCue (id);

    core::CueId first;
    int made = 0;
    for (const auto& fc : flip.cues)
    {
        if (lockedPad[static_cast<size_t> (juce::jlimit (0, 15, fc.pad))])
            continue;
        const auto id = cues.addCue (activeSource, fc.range.start, fc.range.end, len, fc.name);
        if (! id)
            continue;

        auto pb = fc.playback;
        pb.midiNote = firstNote + juce::jlimit (0, 15, fc.pad);
        cues.setPlayback (*id, pb);
        cues.setColour (*id, core::cuePalette[static_cast<size_t> (fc.colourIndex & 15)]);
        if (! first.isValid())
            first = *id;
        ++made;
    }

    if (made > 0 || ! remove.empty())
    {
        if (first.isValid())
            selectedCue = first;
        commitCueChange (std::move (before), "Flip");
    }

    return made;
}

void SampleXProcessor::padPressed (int note, float velocity)
{
    guiToAudio.push ({ GuiEvent::Type::noteOn, juce::jlimit (0, 127, note), juce::jlimit (0.01f, 1.0f, velocity) });
}

void SampleXProcessor::padReleased (int note)
{
    guiToAudio.push ({ GuiEvent::Type::noteOff, juce::jlimit (0, 127, note), 0.0f });
}

void SampleXProcessor::handleNoteEvents()
{
    for (NoteEvent ev; audioToGui.pop (ev);)
    {
        const auto n = static_cast<size_t> (ev.note & 127);

        if (ev.velocity <= 0.0f)
        {
            held[n] = false;

            if (heldNote == ev.note)
            {
                heldNote = -1;
                for (int i = 127; i >= 0 && heldNote < 0; --i)
                    if (held[static_cast<size_t> (i)])
                        heldNote = i;
            }

            continue;
        }

        held[n] = true;
        heldNote = ev.note;
        lastNoteOn[n] = juce::Time::getMillisecondCounter();
        ++revision;

        if (learnTarget.isValid())
        {
            const auto target = learnTarget;
            armLearn ({});
            assignNote (target, ev.note);
        }
        else if (chopping && ev.chopPosition >= 0.0)
        {
            chopMarks.emplace_back (ev.chopPosition, ev.note);
        }
    }

    // The preview voice reached the end of the file.
    if (previewing && previewStarted.load() && previewPlayhead.load() < 0.0)
    {
        previewing = false;
        ++revision;
    }

    // The chop voice reached the end of the file.
    if (chopping && chopStarted.load() && chopPlayhead.load() < 0.0)
        finishLiveChop();
}

juce::int64 SampleXProcessor::getSampleMemoryBytes() const
{
    juce::int64 total = 0;

    for (const auto& slot : sources.slots())
        if (slot->asset != nullptr)
            total += slot->asset->lengthInFrames() * slot->asset->numChannels() * static_cast<juce::int64> (sizeof (float));

    return total;
}

void SampleXProcessor::setKeyMode (core::KeyMode mode)
{
    keyMode = mode;
    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

void SampleXProcessor::setChromaticCue (core::CueId id)
{
    chromaticCue = cues.find (id) != nullptr ? id : core::CueId {};
    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

void SampleXProcessor::setLayerOnCollision (bool layer)
{
    layerOnCollision = layer;
    ++revision;
    refreshStateCache();
}

//==============================================================================
void SampleXProcessor::timerCallback()
{
    pollBackgroundWork();
}

void SampleXProcessor::pollBackgroundWork()
{
    std::optional<juce::MemoryBlock> pending;

    {
        std::scoped_lock lock (stateMutex);
        pending.swap (pendingState);
    }

    if (pending)
        if (auto state = StateSerializer::fromBinary (pending->getData(), pending->getSize()))
            applyState (*state);

    if (sources.poll())
    {
        rebuildInstrument(); // a source became playable (or failed)
        ++revision;
        refreshStateCache(); // fingerprints become known once files are opened
    }

    if (heritagePrinter.poll())
    {
        rebuildInstrument(); // a Heritage print is ready
        ++revision;
    }

    handleNoteEvents();

    if (parametersChangedSinceSave())
        refreshStateCache(); // automation or host change of a parameter

    instrument.collectGarbage();
}

bool SampleXProcessor::parametersChangedSinceSave() const noexcept
{
    return std::abs (outputGain->get() - lastSavedOutputDb) > 1e-4f || std::abs (globalPitch->get() - lastSavedPitch) > 1e-4f
        || std::abs (globalFine->get() - lastSavedFine) > 1e-4f
        || std::abs (fxTape->get() - lastSavedFx[0]) > 1e-4f || std::abs (fxCrush->get() - lastSavedFx[1]) > 1e-4f
        || std::abs (fxFilter->get() - lastSavedFx[2]) > 1e-4f || std::abs (fxSpace->get() - lastSavedFx[3]) > 1e-4f;
}

void SampleXProcessor::refreshStateCache()
{
    ProjectState state;
    state.sources = sources.getRefs();
    state.cues = cues;
    state.activeSource = activeSource;
    state.keyMode = keyMode;
    state.chromaticCue = chromaticCue;
    state.layerOnCollision = layerOnCollision;
    state.outputDb = outputGain->get();
    state.globalPitch = globalPitch->get();
    state.globalFine = globalFine->get();
    lastSavedOutputDb = state.outputDb;
    lastSavedPitch = state.globalPitch;
    lastSavedFine = state.globalFine;
    state.fxTape = fxTape->get();
    state.fxCrush = fxCrush->get();
    state.fxFilter = fxFilter->get();
    state.fxSpace = fxSpace->get();
    lastSavedFx = { state.fxTape, state.fxCrush, state.fxFilter, state.fxSpace };
    auto block = StateSerializer::toBinary (state);
    std::scoped_lock lock (stateMutex);
    stateCache = std::move (block);
}

void SampleXProcessor::applyState (const ProjectState& state)
{
    gestureBefore.reset();
    sources.restore (state.sources);
    cues = state.cues;
    history.clear();
    selectedCue = {};
    activeSource = state.activeSource;
    keyMode = state.keyMode;
    chromaticCue = state.chromaticCue;
    layerOnCollision = state.layerOnCollision;
    *outputGain = state.outputDb;
    *globalPitch = state.globalPitch;
    *globalFine = state.globalFine;
    *fxTape = state.fxTape;
    *fxCrush = state.fxCrush;
    *fxFilter = state.fxFilter;
    *fxSpace = state.fxSpace;
    armLearn ({});

    if (chopping)
    {
        chopping = false;
        chopArmed.store (false);
        chopMarks.clear();
        guiToAudio.push ({ GuiEvent::Type::chopStop, 0, 0.0f });
    }

    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

void SampleXProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (juce::MessageManager::existsAndIsCurrentThread() && parametersChangedSinceSave())
        refreshStateCache();

    std::scoped_lock lock (stateMutex);
    destData = stateCache;
}

void SampleXProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        if (auto state = StateSerializer::fromBinary (data, static_cast<size_t> (sizeInBytes)))
            applyState (*state);

        return; // not a SampleX state: ignore, never crash or corrupt the project
    }

    std::scoped_lock lock (stateMutex);
    pendingState = juce::MemoryBlock (data, static_cast<size_t> (sizeInBytes));
}

} // namespace samplex

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new samplex::SampleXProcessor();
}
