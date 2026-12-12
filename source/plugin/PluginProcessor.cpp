#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace samplex
{

SampleXProcessor::SampleXProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    rebuildInstrument();
    refreshStateCache();
    startTimerHz (30);
}

SampleXProcessor::~SampleXProcessor()
{
    stopTimer();
    sources.clear();
}

void SampleXProcessor::prepareToPlay (double sampleRate, int)
{
    voices.prepare (sampleRate);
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
    buffer.clear();

    const auto* snapshot = instrument.acquire();
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();
    auto* const* out = buffer.getArrayOfWritePointers();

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
            voices.noteOn (snapshot, msg.getChannel(), msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff())
            voices.noteOff (msg.getChannel(), msg.getNoteNumber());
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

    for (const auto& c : cues.cues())
    {
        if (snap->findAsset (c.source) == nullptr)
            continue; // source missing or still opening: the cue becomes playable on the next rebuild

        snap->cues.push_back ({ c.id, c.source, c.range, c.playback });
        activeHasCues = activeHasCues || c.source == activeSource;
    }

    snap->rebuildNoteMap();

    // Until the active source has cues, every note plays the whole file (quick audition).
    if (const auto* asset = snap->findAsset (activeSource); asset != nullptr && ! activeHasCues)
    {
        snap->hasFallback = true;
        snap->fallback.source = activeSource;
        snap->fallback.range = { 0, asset->lengthInFrames() };
    }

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
        commitCueChange (std::move (before), "Edit cue playback");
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

    instrument.collectGarbage();
}

void SampleXProcessor::refreshStateCache()
{
    auto block = StateSerializer::toBinary ({ sources.getRefs(), cues, activeSource });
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
    rebuildInstrument();
    ++revision;
    refreshStateCache();
}

void SampleXProcessor::getStateInformation (juce::MemoryBlock& destData)
{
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
