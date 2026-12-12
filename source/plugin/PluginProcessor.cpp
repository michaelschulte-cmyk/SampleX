#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace samplex
{

SampleXProcessor::SampleXProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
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
    preview.prepare (sampleRate);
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

    const auto* asset = assets.acquire();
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

        preview.render (asset, offsetPtrs, numChannels, end - rendered);
        rendered = end;
    };

    for (const auto meta : midi)
    {
        renderUpTo (juce::jlimit (0, numSamples, meta.samplePosition));
        const auto msg = meta.getMessage();

        if (msg.isNoteOn())
            preview.noteOn (msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff())
            preview.noteOff (msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            preview.allNotesOff();
    }

    renderUpTo (numSamples);
    assets.release();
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
    publishActiveAsset();
    refreshStateCache();
}

void SampleXProcessor::setActiveSource (core::AssetId id)
{
    activeSource = id;
    selectedCue = {};
    publishActiveAsset();
    ++revision;
}

void SampleXProcessor::publishActiveAsset()
{
    const auto* slot = sources.find (activeSource);
    auto asset = slot != nullptr ? slot->asset : nullptr;

    if (asset.get() != assets.getCurrent().get())
        assets.publish (std::move (asset));
}

//==============================================================================
void SampleXProcessor::commitCueChange (core::CueCollection before, const char* description)
{
    history.commit (std::move (before), description);
    ++revision;
    refreshStateCache();
}

std::optional<core::CueId> SampleXProcessor::addCue (core::SourceRange range)
{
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
    const auto* cue = cues.find (id);

    if (cue == nullptr)
        return false;

    auto before = cues;
    const bool lock = ! cue->locked;
    cues.setLocked (id, lock);
    commitCueChange (std::move (before), lock ? "Lock cue" : "Unlock cue");
    return true;
}

bool SampleXProcessor::undo()
{
    auto restored = history.undo (cues);

    if (! restored)
        return false;

    cues = std::move (*restored);

    if (cues.find (selectedCue) == nullptr)
        selectedCue = {};

    ++revision;
    refreshStateCache();
    return true;
}

bool SampleXProcessor::redo()
{
    auto restored = history.redo (cues);

    if (! restored)
        return false;

    cues = std::move (*restored);

    if (cues.find (selectedCue) == nullptr)
        selectedCue = {};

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
        ++revision;
        refreshStateCache(); // fingerprints become known once files are opened
    }

    publishActiveAsset();
    assets.collectGarbage();
}

void SampleXProcessor::refreshStateCache()
{
    auto block = StateSerializer::toBinary ({ sources.getRefs(), cues, activeSource });
    std::scoped_lock lock (stateMutex);
    stateCache = std::move (block);
}

void SampleXProcessor::applyState (const ProjectState& state)
{
    sources.restore (state.sources);
    cues = state.cues;
    history.clear();
    selectedCue = {};
    activeSource = state.activeSource;
    publishActiveAsset();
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
