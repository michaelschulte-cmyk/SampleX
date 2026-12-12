#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "samplex/core/AudioAsset.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>

namespace samplex
{

/** Decodes audio files on background threads into core::AudioAsset objects.

    - Never blocks the message thread or the audio thread.
    - Each load belongs to a source slot. Loads of different slots run independently;
      a new load for the same slot cancels the previous one.
    - The asset is reported as soon as decoding starts, so playback and waveform drawing
      can begin while the rest of the file is still decoding.
    - The original file is only read, never written.
    - Message-thread API. */
class AssetLoader
{
public:
    /** Resource limits for untrusted input. */
    static constexpr int maxChannels = 2;                          // mono and stereo for now
    static constexpr juce::int64 maxBytesInMemory = 2'000'000'000; // ~3 h of 44.1 kHz stereo float
    static constexpr int chunkFrames = 65'536;

    struct Event
    {
        core::AssetId slot;
        core::AudioAssetPtr asset; // set when decoding has started
        juce::String error;        // set when loading failed
        juce::int64 fileSize = 0;
        std::uint64_t token = 0;   // identifies the load request (see load())
    };

    AssetLoader();
    ~AssetLoader();

    /** Starts loading and returns a token that the resulting events carry. Events with an
        outdated token (e.g. from a cancelled load) should be ignored by the caller. */
    std::uint64_t load (core::AssetId slot, const juce::File& file);
    void cancel (core::AssetId slot);
    void cancelAll();

    /** Returns and clears the events produced since the last call. */
    std::vector<Event> takeEvents();

    [[nodiscard]] bool isSupportedFile (const juce::File& file) const;
    [[nodiscard]] juce::String getSupportedWildcard() const;

private:
    class DecodeJob;
    friend class DecodeJob;

    void post (Event e);

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (2).withThreadName ("SampleX decoder") };
    std::atomic<std::uint64_t> nextAssetId { 1 };
    std::map<std::uint64_t, std::shared_ptr<std::atomic<bool>>> cancelFlags; // message thread only

    std::mutex mutex; // guards events; never touched by the audio thread
    std::vector<Event> events;
};

} // namespace samplex
