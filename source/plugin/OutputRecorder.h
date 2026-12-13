#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>

namespace samplex
{

/** Records SampleX's output (everything you play) to a WAV file. The audio thread only hands
    samples to JUCE's ThreadedWriter FIFO (no locks, no file access); a background thread
    writes the file. If the FIFO is ever full, samples are dropped and counted. */
class OutputRecorder
{
public:
    OutputRecorder();
    ~OutputRecorder();

    /** Message thread. Starts a new 24-bit stereo WAV. */
    bool start (const juce::File& file, double sampleRate);
    /** Message thread. Stops and closes the file. */
    void stop();

    [[nodiscard]] bool isRecording() const noexcept { return active.load() != nullptr; }
    [[nodiscard]] double secondsRecorded() const noexcept { return static_cast<double> (samples.load (std::memory_order_relaxed)) / rate; }
    [[nodiscard]] juce::int64 droppedSamples() const noexcept { return dropped.load (std::memory_order_relaxed); }
    [[nodiscard]] juce::File getFile() const { return file; }

    /** Audio thread. */
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;

private:
    juce::TimeSliceThread thread { "SampleX recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> active { nullptr };
    std::atomic<bool> inUse { false };
    std::atomic<juce::int64> samples { 0 }, dropped { 0 };
    double rate = 48000.0;
    juce::File file;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OutputRecorder)
};

} // namespace samplex
