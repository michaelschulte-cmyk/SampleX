#pragma once

#include "samplex/core/Cue.h"
#include "samplex/core/SourceRange.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace samplex::core
{

/** Decoded source audio, stored non-interleaved as 32-bit float.

    Thread model:
    - The buffer is allocated once, at full length, before decoding starts. It is never
      reallocated, so readers can hold pointers into it.
    - A single loader thread writes frames in order and publishes progress through
      framesAvailable() with release semantics.
    - Any thread (including the audio thread) may read frames [0, framesAvailable()).
    - Once isComplete() is true the asset is immutable.
    The original file on disk is never modified. */
class AudioAsset
{
public:
    AudioAsset (AssetId id, int numChannels, SamplePosition lengthInFrames, double sampleRate, std::string sourcePath);

    AudioAsset (const AudioAsset&) = delete;
    AudioAsset& operator= (const AudioAsset&) = delete;

    [[nodiscard]] AssetId id() const noexcept { return assetId; }
    [[nodiscard]] int numChannels() const noexcept { return static_cast<int> (channels.size()); }
    [[nodiscard]] SamplePosition lengthInFrames() const noexcept { return length; }
    [[nodiscard]] double sampleRate() const noexcept { return rate; }
    [[nodiscard]] const std::string& sourcePath() const noexcept { return path; }

    [[nodiscard]] SamplePosition framesAvailable() const noexcept { return available.load (std::memory_order_acquire); }
    [[nodiscard]] bool isComplete() const noexcept { return framesAvailable() >= length; }
    [[nodiscard]] bool hasFailed() const noexcept { return failed.load (std::memory_order_acquire); }

    /** Read pointer for a channel. Only frames below framesAvailable() are valid. */
    [[nodiscard]] const float* channel (int index) const noexcept { return channels[static_cast<size_t> (index)].data(); }

    // Loader-thread API -------------------------------------------------------

    /** Write pointer for the loader thread. Must only write at or above framesAvailable(). */
    [[nodiscard]] float* writePointer (int index) noexcept { return channels[static_cast<size_t> (index)].data(); }

    /** Publishes that all frames below newAvailable are written. Monotonic. */
    void publishFrames (SamplePosition newAvailable) noexcept;

    void markFailed() noexcept { failed.store (true, std::memory_order_release); }

private:
    AssetId assetId;
    SamplePosition length;
    double rate;
    std::string path;
    std::vector<std::vector<float>> channels;
    std::atomic<SamplePosition> available { 0 };
    std::atomic<bool> failed { false };
};

using AudioAssetPtr = std::shared_ptr<AudioAsset>;

} // namespace samplex::core
