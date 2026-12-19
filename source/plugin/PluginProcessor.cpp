#include "PluginProcessor.h"

#include "samplex/core/SmartCut.h"
#include "PluginEditor.h"
#include "StemEngine.h"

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
    cancelStemSplit();
    stemPool.removeAllJobs (true, 30000);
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
    auto handleNoteOn = [this, snapshot] (int channel, int note, float velocity, bool fromPads)
    {
        NoteEvent ev { note, velocity, -1.0, channel == padChannel && fromPads ? 0 : channel };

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

        const float vel = fullLevel.load (std::memory_order_relaxed) ? 1.0f : velocity;
        voices.noteOn (snapshot, channel, note, vel);
        audioToGui.push (ev); // pad lights
        playedNote = { channel, note, vel };
    };

    // Note Repeat: held notes retrigger on the rate's grid (host grid while the transport runs,
    // else from the press), sample-accurate. Fixed-size, no allocation.
    const int repeatIndex = noteRepeatRate.load (std::memory_order_relaxed);
    const bool repeatOn = noteRepeat.load (std::memory_order_relaxed);
    double repeatBpm = hostTempo.load (std::memory_order_relaxed);
    if (repeatBpm <= 0.0)
        repeatBpm = repeatFallbackBpm.load (std::memory_order_relaxed);
    const double repeatSamples = juce::jmax (32.0, repeatRateBeats (repeatIndex) * 60.0 / repeatBpm * currentSampleRate);
    double ppqAtStart = -1.0;
    if (auto* hostPlayHead = getPlayHead())
        if (const auto position = hostPlayHead->getPosition(); position && position->getIsPlaying())
            ppqAtStart = position->getPpqPosition().orFallback (-1.0);

    auto firstTick = [&] (int pos)
    {
        if (ppqAtStart >= 0.0 && hostTempo.load (std::memory_order_relaxed) > 0.0)
        {
            // Next grid line after the press, on the host's beat grid.
            const double samplesPerBeat = 60.0 / repeatBpm * currentSampleRate;
            const double ppq = ppqAtStart + pos / samplesPerBeat;
            const double step = repeatRateBeats (repeatIndex);
            const double next = (std::floor (ppq / step + 1e-9) + 1.0) * step;
            return static_cast<double> (pos) + (next - ppq) * samplesPerBeat;
        }
        return static_cast<double> (pos) + repeatSamples;
    };

    auto holdNote = [&] (int pos)
    {
        if (playedNote.note < 0)
            return;
        if (repeatOn)
        {
            for (auto& h : repeatHeld)
                if (h.note < 0 || (h.note == playedNote.note && h.channel == playedNote.channel))
                {
                    h = { playedNote.channel, playedNote.note, playedNote.velocity, firstTick (pos) };
                    break;
                }
        }
        playedNote.note = -1;
    };

    auto releaseNote = [&] (int channel, int note)
    {
        for (auto& h : repeatHeld)
            if (h.note == note && h.channel == channel)
                h.note = -1;
    };

    if (! repeatOn)
        for (auto& h : repeatHeld)
            h.note = -1;

    // Events from the GUI apply at the start of the block.
    bool startedChop = false, startedPreview = false;

    for (GuiEvent ev; guiToAudio.pop (ev);)
    {
        switch (ev.type)
        {
            case GuiEvent::Type::noteOn:
                handleNoteOn (padChannel, ev.note, ev.velocity, true);
                holdNote (0);
                break;
            case GuiEvent::Type::noteOff:
                voices.noteOff (padChannel, ev.note);
                releaseNote (padChannel, ev.note);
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
            case GuiEvent::Type::conceptStart:
                voices.noteOff (internalChannel, conceptNote);
                if (snapshot != nullptr && snapshot->hasConceptPreview)
                    voices.trigger (snapshot, snapshot->conceptPreview, internalChannel, conceptNote, 1.0f);
                break;
            case GuiEvent::Type::conceptStop: voices.noteOff (internalChannel, conceptNote); break;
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

    // Renders up to `end`, retriggering held notes on their repeat ticks on the way.
    auto advanceTo = [&] (int end)
    {
        for (;;)
        {
            RepeatHeld* due = nullptr;
            for (auto& h : repeatHeld)
                if (h.note >= 0 && h.nextTick < static_cast<double> (end) && (due == nullptr || h.nextTick < due->nextTick))
                    due = &h;
            if (due == nullptr)
                break;
            const int at = juce::jlimit (rendered, end, static_cast<int> (std::ceil (due->nextTick)));
            renderUpTo (at);
            voices.noteOff (due->channel, due->note);
            voices.noteOn (snapshot, due->channel, due->note, due->velocity);
            audioToGui.push ({ due->note, due->velocity, -1.0, due->channel == padChannel ? 0 : due->channel });
            due->nextTick += repeatSamples;
        }
        renderUpTo (end);
    };

    for (const auto meta : midi)
    {
        advanceTo (juce::jlimit (0, numSamples, meta.samplePosition));
        const auto msg = meta.getMessage();

        if (msg.isNoteOn())
        {
            handleNoteOn (msg.getChannel(), msg.getNoteNumber(), msg.getFloatVelocity(), false);
            holdNote (rendered);
        }
        else if (msg.isNoteOff())
        {
            releaseNote (msg.getChannel(), msg.getNoteNumber());
            voices.noteOff (msg.getChannel(), msg.getNoteNumber());
            audioToGui.push ({ msg.getNoteNumber(), 0.0f, -1.0 });
        }
        else if (msg.isSustainPedalOn())
            voices.sustainPedal (msg.getChannel(), true);
        else if (msg.isSustainPedalOff())
            voices.sustainPedal (msg.getChannel(), false);
        else if (msg.isAllSoundOff() || msg.isResetAllControllers())
        {
            voices.panic();
            for (auto& h : repeatHeld)
                h.note = -1;
        }
        else if (msg.isAllNotesOff())
        {
            voices.allNotesOff();
            for (auto& h : repeatHeld)
                h.note = -1;
        }
    }

    advanceTo (numSamples);
    for (auto& h : repeatHeld)
        if (h.note >= 0)
            h.nextTick -= numSamples; // ticks are kept relative to the next block's start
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

    // Source DNA: each source plays its media print once it is ready (same length and rate,
    // so cue positions stay valid); Heritage prints are then made from the coloured source.
    std::map<std::uint64_t, core::AudioAssetPtr> playAssets;
    std::vector<core::AssetId> mediaSources;

    for (const auto& ref : sources.getRefs())
        if (const auto* slot = sources.find (ref.id); slot != nullptr && slot->asset != nullptr)
        {
            auto asset = slot->asset;

            if (mediaDna.isActive())
            {
                mediaSources.push_back (ref.id);

                if (! mediaCompare)
                    if (auto print = mediaPrinter.get (ref.id, slot->asset, mediaDna))
                        asset = std::move (print);
            }

            playAssets[ref.id.value] = asset;
            snap->sources.push_back ({ ref.id, asset });
        }

    mediaPrinter.retain (mediaSources);

    bool activeHasCues = false;
    std::vector<core::CueId> heritageCues;

    // Heritage: a cue with a ready print plays the print (record stage done offline); until
    // then it plays dry. Positions and loops are mapped into print frames.
    const auto playable = [this, &snap, &heritageCues, &playAssets] (const core::Cue& c) -> core::PlayableCue
    {
        core::PlayableCue pc;
        pc.id = c.id;
        pc.source = c.source;
        pc.range = c.range;
        pc.playback = c.playback;

        if (! c.playback.heritage.isActive())
            return pc;

        heritageCues.push_back (c.id);
        const auto found = playAssets.find (c.source.value);

        if (found == playAssets.end())
            return pc;

        const auto* print = heritagePrinter.get (c.id, found->second, c.range, c.playback.heritage);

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

    // 16 Levels: the bank's pads play one cue in 16 steps (they override what is mapped there).
    if (sixteenMode != SixteenLevels::off)
    {
        const core::PlayableCue* base = nullptr;
        for (const auto& pc : snap->cues)
            if (pc.id == sixteenCue)
                base = &pc;
        if (base != nullptr)
        {
            const auto copy = *base;
            for (int i = 0; i < 16; ++i)
            {
                auto pc = copy;
                auto& pb = pc.playback;
                switch (sixteenMode)
                {
                    case SixteenLevels::pitch:    pb.pitchSemitones = juce::jlimit (-48.0f, 48.0f, pb.pitchSemitones + static_cast<float> (i - 7)); break;
                    case SixteenLevels::velocity:
                        pb.gainDb += juce::Decibels::gainToDecibels (static_cast<float> (i + 1) / 16.0f);
                        pb.velocitySensitivity = 0.0f;
                        break;
                    case SixteenLevels::release:  pb.releaseMs = std::min (3000.0f, 10.0f * std::pow (1.45f, static_cast<float> (i))); break;
                    case SixteenLevels::start:
                    {
                        const auto len = pc.range.length();
                        const auto offset = len * i / 16;
                        pc.range.start += offset;
                        if (pc.heritagePrint)
                            pc.displayOffset += static_cast<double> (offset) * pc.displayScale;
                        break;
                    }
                    case SixteenLevels::off: break;
                }
                pb.sanitise();
                const int note = 36 + 16 * sixteenBank + i;
                if (note > 127)
                    break;
                snap->cues.push_back (pc);
                snap->noteMap[static_cast<size_t> (note)] = { static_cast<int> (snap->cues.size()) - 1 };
            }
        }
    }

    if (conceptAsset != nullptr)
    {
        snap->sources.push_back ({ conceptAsset->id(), conceptAsset });
        snap->hasConceptPreview = true;
        snap->conceptPreview.source = conceptAsset->id();
        snap->conceptPreview.range = { 0, conceptAsset->lengthInFrames() };
        snap->conceptPreview.playback.mode = core::PlayMode::gate;
        snap->conceptPreview.playback.releaseMs = 30.0f;
    }

    heritagePrinter.retain (heritageCues);
    lastSnapshot = snap;
    instrument.publish (std::move (snap));
}

void SampleXProcessor::setMediaDna (const core::MediaDna& dna)
{
    auto d = dna;
    d.sanitise();

    if (d == mediaDna)
        return;

    mediaDna = d;
    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

int SampleXProcessor::setHeritageForAll (core::HeritageModel model)
{
    endCueEditGesture();
    auto before = cues;
    int changed = 0;

    for (const auto& c : before.cues())
    {
        if (c.source != activeSource || c.locked || c.playback.heritage.model == model)
            continue;

        auto pb = c.playback;
        const float rec = pb.heritage.recordSemitones;
        pb.heritage = core::heritage::preset (model);
        pb.heritage.recordSemitones = model == core::HeritageModel::off ? 0.0f : rec;
        if (model == core::HeritageModel::off)
            pb.pitchSemitones += rec; // undo a 45 RPM compensation
        pb.sanitise();
        if (cues.setPlayback (c.id, pb))
            ++changed;
    }

    if (changed > 0)
        commitCueChange (std::move (before), "Sampling machine");

    return changed;
}

void SampleXProcessor::setMediaCompare (bool playOriginal)
{
    if (mediaCompare == playOriginal)
        return;

    mediaCompare = playOriginal;
    rebuildInstrument();
    ++revision;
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

int SampleXProcessor::applyToCues (const std::vector<core::CueId>& ids, const std::function<void (core::CuePlayback&)>& change)
{
    const bool own = ! gestureBefore.has_value();
    if (own)
        beginCueEditGesture();
    int n = 0;
    for (const auto id : ids)
        if (const auto* c = cues.find (id); c != nullptr && ! c->locked)
        {
            auto pb = c->playback;
            change (pb);
            pb.sanitise();
            n += setCuePlayback (id, pb) ? 1 : 0;
        }
    if (own)
        endCueEditGesture();
    return n;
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
    int taken = 0, layered = 0;

    if (note >= 0)
        for (const auto& c : cues.cues())
            if (c.id != keep && c.playback.midiNote == note)
            {
                if (layerOnCollision || c.locked)
                {
                    ++layered;
                    continue;
                }
                auto pb = c.playback;
                pb.midiNote = -1;
                if (cues.setPlayback (c.id, pb))
                    ++taken;
            }

    reportMapping (keep, note, taken);
    if (layered > 0)
        mappingMessage << "  " << juce::String (layered) << (layered == 1 ? " other cue plays" : " other cues play") << " on this note too (layer or locked).";
    return taken > 0;
}

void SampleXProcessor::reportMapping (core::CueId id, int note, int taken)
{
    if (note < 0)
        return;
    juce::String pad;
    if (note >= 36 && note < 100)
        pad << juce::String::charToString (static_cast<juce::juce_wchar> ('A' + (note - 36) / 16)) << juce::String ((note - 36) % 16 + 1).paddedLeft ('0', 2) << ", ";
    mappingMessage = "Cue " + juce::String (id.value) + " mapped to " + pad + "note " + juce::String (note) + ".";
    if (taken > 0)
        mappingMessage << " Taken from " << juce::String (taken) << (taken == 1 ? " other cue" : " other cues")
                       << " (Undo brings it back; Layer keeps both).";
    mappingMessageTime = juce::Time::getMillisecondCounter();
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

bool SampleXProcessor::swapPads (int noteA, int noteB)
{
    endCueEditGesture();
    if (noteA == noteB || noteA < 0 || noteB < 0 || noteA > 127 || noteB > 127)
        return false;

    auto before = cues;
    bool changed = false;
    for (const auto& c : before.cues())
    {
        if (c.locked || (c.playback.midiNote != noteA && c.playback.midiNote != noteB))
            continue;
        auto pb = c.playback;
        pb.midiNote = pb.midiNote == noteA ? noteB : noteA;
        changed = cues.setPlayback (c.id, pb) || changed;
    }

    if (changed)
    {
        mappingMessage = "Pads swapped (notes " + juce::String (noteA) + " and " + juce::String (noteB) + ").";
        mappingMessageTime = juce::Time::getMillisecondCounter();
        commitCueChange (std::move (before), "Swap pads");
    }
    return changed;
}

bool SampleXProcessor::duplicatePad (int fromNote, int toNote)
{
    endCueEditGesture();
    if (fromNote == toNote || toNote < 0 || toNote > 127)
        return false;

    auto before = cues;
    std::vector<core::Cue> sourceCues;
    for (const auto& c : cues.cues())
        if (c.playback.midiNote == fromNote)
            sourceCues.push_back (c);
    if (sourceCues.empty())
        return false;

    core::CueId last;
    for (const auto& c : sourceCues)
        if (const auto id = cues.addCue (c.source, c.range.start, c.range.end, sources.lengthOf (c.source)))
        {
            auto pb = c.playback;
            pb.midiNote = -1; // the note is given after the collision check
            cues.setPlayback (*id, pb);
            cues.setName (*id, c.name.empty() ? std::string() : c.name + " copy");
            cues.setColour (*id, c.colourArgb);
            last = *id;
        }
    if (! last.isValid())
        return false;

    takeNoteFromOthers (last, toNote);
    for (const auto& c : cues.cues()) // every copy gets the target note
        if (before.find (c.id) == nullptr)
        {
            auto pb = c.playback;
            pb.midiNote = toNote;
            cues.setPlayback (c.id, pb);
        }
    selectedCue = last;
    mappingMessage = "Pad copied as new cues. " + mappingMessage;
    commitCueChange (std::move (before), "Duplicate pad");
    return true;
}

void SampleXProcessor::loadFileToPad (const juce::File& file, int note)
{
    const auto id = sources.addSource (file);
    if (! id.isValid())
        return;
    setActiveSource (id);
    pendingPadLoads.emplace_back (id, note);
    refreshStateCache();
}

std::optional<core::CueId> SampleXProcessor::addCueOnNote (core::SourceRange range, int note, int midiChannel)
{
    endCueEditGesture();
    auto before = cues;
    const auto id = cues.addCue (activeSource, range.start, range.end, sources.lengthOf (activeSource));

    if (! id)
        return std::nullopt;

    auto pb = cues.find (*id)->playback;
    pb.midiNote = note;
    pb.midiChannel = juce::jlimit (0, 16, midiChannel);
    cues.setPlayback (*id, pb);
    takeNoteFromOthers (*id, note);
    selectedCue = *id;
    commitCueChange (std::move (before), "Add cue to pad");
    return id;
}

void SampleXProcessor::armCreate (core::SourceRange range)
{
    if (range.isEmpty() || sources.lengthOf (activeSource) <= 0)
    {
        if (pendingCreate)
        {
            pendingCreate.reset();
            learnArmed.store (learnTarget.isValid());
            ++revision;
        }
        return;
    }

    learnTarget = {};
    pendingCreate = range;
    learnArmed.store (true);
    ++revision;
}

void SampleXProcessor::armLearn (core::CueId id)
{
    pendingCreate.reset();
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

juce::AudioBuffer<float> SampleXProcessor::bounceCue (core::CueId id, double seconds, double& sampleRate, bool repeat) const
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
    const auto limit = repeat || loops ? maxFrames : static_cast<int> (600.0 * sampleRate);

    // One pass (or the whole time for looping cues).
    std::vector<float> left, right;
    juce::AudioBuffer<float> chunk (2, block);
    engine->trigger (lastSnapshot.get(), *cue, 0, note, 1.0f);
    bool released = false;
    for (int rendered = 0; rendered < limit;)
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
    const auto passes = loops || ! repeat ? 1 : std::max<size_t> (1, (static_cast<size_t> (maxFrames) + len - 1) / len);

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

juce::File SampleXProcessor::resampleCue (core::CueId id)
{
    const auto* cue = cues.find (id);
    const auto* slot = cue != nullptr ? sources.find (cue->source) : nullptr;
    if (cue == nullptr || slot == nullptr || slot->asset == nullptr)
        return {};

    // Loops: hold one cycle of the cue's own length (at its speed), plus the release.
    const double regionSeconds = static_cast<double> (cue->range.length()) / slot->asset->sampleRate();
    double rate = 0.0;
    const auto buffer = bounceCue (id, regionSeconds * 4.0 + cue->playback.releaseMs / 1000.0, rate, false);
    if (buffer.getNumSamples() == 0)
        return {};

    auto folder = getExportFolder().getChildFile ("Resampled");
    folder.createDirectory();
    const auto base = juce::File::createLegalFileName (juce::File (slot->ref.path).getFileNameWithoutExtension()
                                                      + " - cue " + juce::String (id.value) + " resampled");
    auto file = folder.getNonexistentChildFile (base, ".wav", false);

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    const auto options = juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24);
    auto writer = wav.createWriterFor (stream, options);
    if (writer == nullptr)
        return {};
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    writer.reset();

    loadFile (file);
    return file;
}

juce::AudioBuffer<float> SampleXProcessor::renderFlip (const core::FlipResult& flip, double stepSeconds, double& sampleRate) const
{
    sampleRate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    if (lastSnapshot == nullptr || flip.cues.empty())
        return {};
    const auto* source = lastSnapshot->findAsset (activeSource); // the Source DNA print, if any
    if (source == nullptr || ! source->isComplete())
        return {};

    // A private snapshot: the live sources plus the concept's cues (and their Heritage prints).
    auto snap = std::make_shared<core::InstrumentSnapshot>();
    snap->sources = lastSnapshot->sources;
    std::vector<core::FlipCue> ordered (flip.cues.begin(), flip.cues.end());
    std::sort (ordered.begin(), ordered.end(), [] (const auto& x, const auto& y) { return x.pad < y.pad; });
    std::uint64_t printId = (std::uint64_t { 1 } << 62) + 1000;
    for (const auto& fc : ordered)
    {
        core::PlayableCue pc;
        pc.id = core::CueId { static_cast<std::uint64_t> (fc.pad + 1) };
        pc.source = activeSource;
        pc.range = fc.range;
        pc.playback = fc.playback;
        pc.playback.mode = core::PlayMode::gate;
        if (fc.playback.heritage.isActive())
        {
            auto print = core::heritage::render (*source, fc.range, fc.playback.heritage, core::AssetId { printId++ });
            if (print.asset != nullptr)
            {
                snap->sources.push_back ({ print.asset->id(), print.asset });
                pc.source = print.asset->id();
                pc.range = { 0, print.asset->lengthInFrames() };
                pc.heritagePrint = true;
            }
        }
        snap->cues.push_back (pc);
    }

    auto engine = std::make_unique<core::VoiceEngine>();
    engine->prepare (sampleRate);
    engine->setTempo (getHostTempo());
    engine->setGlobalPitch (static_cast<double> (globalPitch->get()) + static_cast<double> (globalFine->get()) / 100.0);

    const int step = juce::jmax (256, static_cast<int> (juce::jlimit (0.15, 2.0, stepSeconds) * sampleRate));
    const int hold = static_cast<int> (step * 0.92);
    const int total = step * static_cast<int> (snap->cues.size()) + static_cast<int> (0.4 * sampleRate);
    juce::AudioBuffer<float> out (2, total);
    out.clear();
    constexpr int block = 256;
    float* ptrs[2] {};
    for (int pos = 0, k = 0; pos < total; pos += block)
    {
        // Note-ons and offs land on block starts (about 5 ms grid; good enough for a preview).
        while (k < static_cast<int> (snap->cues.size()) && k * step <= pos)
        {
            engine->trigger (snap.get(), snap->cues[static_cast<size_t> (k)], 0, 36 + k, 1.0f);
            ++k;
        }
        for (int j = 0; j < k; ++j)
            if (j * step + hold <= pos && j * step + hold > pos - block)
                engine->noteOff (0, 36 + j);
        const int n = juce::jmin (block, total - pos);
        ptrs[0] = out.getWritePointer (0, pos);
        ptrs[1] = out.getWritePointer (1, pos);
        engine->render (snap.get(), ptrs, 2, n);
    }
    return out;
}

double SampleXProcessor::previewFlip (const core::FlipResult& flip, double stepSeconds)
{
    stopFlipPreview();
    double rate = 0.0;
    const auto buffer = renderFlip (flip, stepSeconds, rate);
    if (buffer.getNumSamples() == 0)
        return 0.0;

    static std::uint64_t counter = 0;
    auto asset = std::make_shared<core::AudioAsset> (core::AssetId { (std::uint64_t { 1 } << 62) + (++counter % 1000) }, 2,
                                                     buffer.getNumSamples(), rate, std::string {});
    for (int ch = 0; ch < 2; ++ch)
        std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + buffer.getNumSamples(), asset->writePointer (ch));
    asset->publishFrames (buffer.getNumSamples());
    conceptAsset = std::move (asset);
    rebuildInstrument();
    guiToAudio.push ({ GuiEvent::Type::conceptStart, 0, 1.0f });
    const double seconds = buffer.getNumSamples() / rate;
    conceptEndsAt = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (seconds * 1000.0);
    ++revision;
    return seconds;
}

void SampleXProcessor::stopFlipPreview()
{
    if (conceptAsset == nullptr)
        return;
    guiToAudio.push ({ GuiEvent::Type::conceptStop, 0, 0.0f });
    conceptEndsAt = 0;
    ++revision;
}

bool SampleXProcessor::isFlipPreviewing() const noexcept
{
    return conceptEndsAt != 0 && juce::Time::getMillisecondCounter() < conceptEndsAt;
}

juce::File SampleXProcessor::exportFlipMidi (const core::FlipResult& flip, int bank, double bpm) const
{
    if (flip.cues.empty())
        return {};
    bpm = bpm > 0.0 ? bpm : 90.0;
    constexpr int ppq = 960;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (static_cast<int> (60'000'000.0 / bpm)), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    std::vector<int> pads;
    for (const auto& c : flip.cues)
        pads.push_back (c.pad);
    std::sort (pads.begin(), pads.end());
    for (size_t i = 0; i < pads.size(); ++i)
    {
        const int note = juce::jlimit (0, 127, 36 + 16 * bank + pads[i]);
        const double t = static_cast<double> (i) * ppq;
        seq.addEvent (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (100)), t);
        seq.addEvent (juce::MidiMessage::noteOff (1, note), t + ppq * 0.9);
    }
    seq.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (ppq);
    midi.addTrack (seq);

    const auto* slot = sources.find (activeSource);
    const auto base = slot != nullptr ? juce::File (slot->ref.path).getFileNameWithoutExtension() : juce::String ("Flip");
    auto folder = getExportFolder().getChildFile ("Flips");
    folder.createDirectory();
    auto name = juce::File::createLegalFileName (base + " - " + juce::String (flip.title) + ".mid");
    auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (name).upToLastOccurrenceOf (".mid", false, false), ".mid", false);
    juce::FileOutputStream stream (file);
    if (! stream.openedOk() || ! midi.writeTo (stream))
        return {};
    return file;
}

struct SampleXProcessor::StemJob
{
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancel { false }, done { false };
    juce::Array<juce::File> files;   // written by the job, read after done
    juce::String error;
    std::unique_ptr<core::stems::Separator> separator; // opened by the job, freed with it (about 160 MB)
};

bool SampleXProcessor::isStemModelInstalled()
{
    return StemEngine::findInstall().isValid();
}

bool SampleXProcessor::startStemSplit()
{
    const auto* slot = getActiveSlot();
    if (stemJob != nullptr || slot == nullptr || slot->asset == nullptr || ! slot->asset->isComplete())
        return false;

    auto job = std::make_shared<StemJob>();
    const auto asset = slot->asset; // the original (before Source DNA): stems are new raw sources
    const auto base = juce::File (slot->ref.path).getFileNameWithoutExtension();
    stemJob = job;
    stemMessage = {};
    ++revision;

    stemPool.addJob ([job, asset, base]
    {
        {
            juce::String error;
            job->separator = StemEngine::open (StemEngine::findInstall(), error);
            if (job->separator == nullptr)
            {
                job->error = error;
                job->done = true;
                return;
            }
        }
        core::stems::Progress progress { [job] (float p)
        {
            job->progress = p * 0.95f;
            return ! job->cancel.load();
        } };
        auto result = job->separator->separate (*asset, core::AssetId { 1 }, progress);
        if (! result.ok())
        {
            job->error = result.error == "cancelled" ? juce::String ("Stems cancelled") : juce::String ("Stems failed: ") + result.error;
            job->done = true;
            return;
        }

        auto folder = getExportFolder().getChildFile ("Stems");
        folder.createDirectory();
        for (size_t k = 0; k < result.stems.size() && ! job->cancel.load(); ++k)
        {
            const auto& st = *result.stems[k];
            auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (base + " - " + juce::String (result.names[k])), ".wav", false);
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            const auto options = juce::AudioFormatWriterOptions {}.withSampleRate (st.sampleRate())
                                                                   .withNumChannels (st.numChannels()).withBitsPerSample (24);
            auto writer = wav.createWriterFor (stream, options);
            if (writer == nullptr)
            {
                job->error = "Could not write " + file.getFullPathName();
                break;
            }
            std::vector<const float*> ptrs;
            for (int c = 0; c < st.numChannels(); ++c)
                ptrs.push_back (st.channel (c));
            writer->writeFromFloatArrays (ptrs.data(), st.numChannels(), static_cast<int> (st.lengthInFrames()));
            writer.reset();
            job->files.add (file);
        }
        job->separator.reset();
        job->progress = 1.0f;
        job->done = true;
    });
    return true;
}

void SampleXProcessor::cancelStemSplit()
{
    if (stemJob != nullptr)
        stemJob->cancel = true;
}

SampleXProcessor::StemStatus SampleXProcessor::getStemStatus() const
{
    StemStatus s;
    s.running = stemJob != nullptr;
    s.progress = stemJob != nullptr ? stemJob->progress.load() : 0.0f;
    s.message = stemMessage;
    s.messageTime = stemMessageTime;
    s.failed = stemFailed;
    s.serial = stemMessageSerial;
    return s;
}

const char* SampleXProcessor::repeatRateName (int index) noexcept
{
    static const char* names[] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T", "1/64" };
    return names[juce::jlimit (0, numRepeatRates - 1, index)];
}

double SampleXProcessor::repeatRateBeats (int index) noexcept
{
    static const double beats[] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625 };
    return beats[juce::jlimit (0, numRepeatRates - 1, index)];
}

void SampleXProcessor::setSixteenLevels (SixteenLevels mode, core::CueId cue, int bank)
{
    if (cues.find (cue) == nullptr)
        mode = SixteenLevels::off;
    sixteenMode = mode;
    sixteenCue = mode == SixteenLevels::off ? core::CueId {} : cue;
    sixteenBank = juce::jlimit (0, 3, bank);
    rebuildInstrument();
    ++revision;
}

juce::String SampleXProcessor::sixteenLevelsLabel (SixteenLevels mode, int pad)
{
    switch (mode)
    {
        case SixteenLevels::pitch:    return (pad - 7 > 0 ? "+" : "") + juce::String (pad - 7) + " ST";
        case SixteenLevels::velocity: return juce::String (juce::roundToInt ((pad + 1) * 100.0 / 16.0)) + " %";
        case SixteenLevels::release:  return juce::String (juce::roundToInt (std::min (3000.0f, 10.0f * std::pow (1.45f, static_cast<float> (pad))))) + " MS";
        case SixteenLevels::start:    return "START " + juce::String (pad) + "/16";
        case SixteenLevels::off:      break;
    }
    return {};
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

        if (pendingCreate)
        {
            const auto range = *pendingCreate;
            pendingCreate.reset();
            learnArmed.store (false);

            if (const auto id = addCueOnNote (range, ev.note, ev.channel))
                createdByHold = *id;
        }
        else if (learnTarget.isValid())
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

    // Stems finished: add them as new sources; the original stays active.
    if (stemJob != nullptr && stemJob->done.load())
    {
        const auto job = std::exchange (stemJob, nullptr);
        lastStemFiles = job->files;
        stemFailed = false;
        if (job->error.isEmpty() && ! job->files.isEmpty())
        {
            // New sources (the original stays active), each mapped whole onto a free pad.
            std::vector<int> used;
            for (const auto& c : cues.cues())
                used.push_back (c.playback.midiNote);
            juce::StringArray pads;
            int note = 36;
            for (const auto& f : job->files)
            {
                const auto id = sources.addSource (f);
                if (! id.isValid())
                    continue;
                while (note < 100 && std::find (used.begin(), used.end(), note) != used.end())
                    ++note;
                if (note < 100)
                {
                    pendingPadLoads.emplace_back (id, note);
                    used.push_back (note);
                    pads.add (juce::String::charToString (static_cast<juce::juce_wchar> ('A' + (note - 36) / 16)) + juce::String ((note - 36) % 16 + 1));
                }
            }
            refreshStateCache();
            stemMessage = juce::String (job->files.size()) + " stems ready" + (pads.isEmpty() ? juce::String() : " on pads " + pads.joinIntoString (", "))
                        + " (vocals, drums, bass, other). Also new samples in the source list and WAVs in the Stems folder.";
        }
        else
        {
            stemMessage = job->error.isNotEmpty() ? job->error : juce::String ("Stems cancelled");
            stemFailed = job->error.isNotEmpty() && ! job->error.startsWith ("Stems cancelled");
        }
        ++stemMessageSerial;
        stemMessageTime = juce::Time::getMillisecondCounter();
        ++revision;
    }

    // Audio dropped on a pad: map the whole file once it is decoded.
    for (auto it = pendingPadLoads.begin(); it != pendingPadLoads.end();)
    {
        const auto* slot = sources.find (it->first);
        if (slot == nullptr || slot->status == SourceManager::Status::failed || slot->status == SourceManager::Status::missing)
        {
            it = pendingPadLoads.erase (it);
            continue;
        }
        if (slot->asset == nullptr || ! slot->asset->isComplete())
        {
            ++it;
            continue;
        }
        const auto [id, note] = *it;
        it = pendingPadLoads.erase (it);
        const auto previous = activeSource;
        activeSource = id;
        addCueOnNote ({ 0, slot->asset->lengthInFrames() }, note);
        activeSource = previous;
    }

    if (mediaPrinter.poll())
    {
        rebuildInstrument(); // a Source DNA print is ready
        ++revision;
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
    state.media = mediaDna;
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
    mediaDna = state.media;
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
