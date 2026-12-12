#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "samplex/core/AudioAsset.h"

#include <atomic>
#include <mutex>

namespace samplex
{

/** Decodes audio files on a background thread into core::AudioAsset objects.

    - Never blocks the message thread or the audio thread.
    - The asset is handed out as soon as decoding starts (takePendingAsset), so playback
      and waveform drawing can begin while the rest of the file is still decoding.
    - The original file is only read, never written.
    - Message-thread API, except where noted. */
class AssetLoader
{
public:
    /** Resource limits for untrusted input. */
    static constexpr int maxChannels = 2;                       // mono and stereo for now
    static constexpr juce::int64 maxBytesInMemory = 2'000'000'000; // ~3 h of 44.1 kHz stereo float
    static constexpr int chunkFrames = 65'536;

    enum class Status { idle, loading, done, failed };

    AssetLoader();
    ~AssetLoader();

    /** Starts loading. Cancels a load that is still running. */
    void load (const juce::File& file);

    void cancel();

    /** Returns a newly created asset once, then nullptr. */
    core::AudioAssetPtr takePendingAsset();

    [[nodiscard]] Status getStatus() const noexcept { return status.load(); }
    [[nodiscard]] juce::String getError() const;
    [[nodiscard]] bool isSupportedFile (const juce::File& file) const;
    [[nodiscard]] juce::String getSupportedWildcard() const;

private:
    class DecodeJob;
    friend class DecodeJob;

    void setPending (std::uint64_t generation, core::AudioAssetPtr asset);
    void setFailed (std::uint64_t generation, const juce::String& message);

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("SampleX decoder") };
    std::atomic<Status> status { Status::idle };
    std::atomic<std::uint64_t> nextAssetId { 1 };
    std::atomic<std::uint64_t> generation { 0 };

    mutable std::mutex mutex; // never touched by the audio thread
    core::AudioAssetPtr pending;
    juce::String error;
};

} // namespace samplex
