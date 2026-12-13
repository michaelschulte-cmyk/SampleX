#include "OutputRecorder.h"

#include <thread>

namespace samplex
{

OutputRecorder::OutputRecorder() = default;

OutputRecorder::~OutputRecorder()
{
    stop();
    thread.stopThread (2000);
}

bool OutputRecorder::start (const juce::File& f, double sampleRate)
{
    stop();
    f.getParentDirectory().createDirectory();
    f.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        return false;

    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr)
        return false;

    if (! thread.isThreadRunning())
        thread.startThread();

    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    file = f;
    samples.store (0);
    dropped.store (0);
    writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), thread, 1 << 17);
    active.store (writer.get());
    return true;
}

void OutputRecorder::stop()
{
    if (writer == nullptr)
        return;

    // Dekker-style hand-off (seq_cst): after this loop the audio thread no longer uses it.
    active.store (nullptr);
    while (inUse.load())
        std::this_thread::yield();

    writer.reset(); // flushes the FIFO and closes the file
}

void OutputRecorder::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    inUse.store (true);
    if (auto* w = active.load(); w != nullptr && numChannels > 0 && numSamples > 0)
    {
        const float* stereo[2] = { channels[0], channels[numChannels > 1 ? 1 : 0] };
        if (w->write (stereo, numSamples))
            samples.fetch_add (numSamples, std::memory_order_relaxed);
        else
            dropped.fetch_add (numSamples, std::memory_order_relaxed);
    }
    inUse.store (false);
}

} // namespace samplex
