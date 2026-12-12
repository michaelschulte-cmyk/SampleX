#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace samplex
{

SampleXProcessor::SampleXProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    startTimerHz (30);
}

SampleXProcessor::~SampleXProcessor()
{
    stopTimer();
    loader.cancel();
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
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    auto* const* out = buffer.getArrayOfWritePointers();

    // Sample-accurate: render up to each MIDI event, then apply it.
    int rendered = 0;
    float* offsetPtrs[2] {};

    auto renderUpTo = [&] (int end)
    {
        if (end <= rendered)
            return;

        for (int ch = 0; ch < juce::jmin (numChannels, 2); ++ch)
            offsetPtrs[ch] = out[ch] + rendered;

        preview.render (asset, offsetPtrs, juce::jmin (numChannels, 2), end - rendered);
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

void SampleXProcessor::loadFile (const juce::File& file)
{
    sourcePath = file.getFullPathName();
    loader.load (file);
}

void SampleXProcessor::timerCallback()
{
    pollBackgroundWork();
}

void SampleXProcessor::pollBackgroundWork()
{
    if (auto asset = loader.takePendingAsset())
    {
        peakCache = std::make_unique<core::PeakCache> (*asset);
        assets.publish (asset); // audio thread may start playing immediately
        ++waveformRevision;
    }

    if (peakCache != nullptr && peakCache->update())
        ++waveformRevision;

    assets.collectGarbage();
}

void SampleXProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state ("SampleXState");
    state.setProperty ("version", stateVersion, nullptr);
    state.setProperty ("sourcePath", sourcePath, nullptr);
    juce::MemoryOutputStream stream (destData, false);
    state.writeToStream (stream);
}

void SampleXProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    const auto state = juce::ValueTree::readFromData (data, static_cast<size_t> (sizeInBytes));

    if (! state.isValid() || ! state.hasType ("SampleXState"))
        return; // never crash or corrupt the project on unknown data

    const auto path = state.getProperty ("sourcePath").toString();

    if (path.isNotEmpty() && juce::File::isAbsolutePath (path))
    {
        // Missing files are reported by the loader; the path is kept so that saving the
        // project again does not lose the reference (missing-file recovery, Phase 4).
        sourcePath = path;
        loader.load (juce::File (path));
    }
}

} // namespace samplex

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new samplex::SampleXProcessor();
}
