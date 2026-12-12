#include "samplex/core/AudioAsset.h"

#include <algorithm>

namespace samplex::core
{

AudioAsset::AudioAsset (AssetId id, int numChannels, SamplePosition lengthInFrames, double sampleRate, std::string sourcePath)
    : assetId (id),
      length (std::max<SamplePosition> (0, lengthInFrames)),
      rate (sampleRate),
      path (std::move (sourcePath)),
      channels (static_cast<size_t> (std::max (1, numChannels)), std::vector<float> (static_cast<size_t> (length), 0.0f))
{
}

void AudioAsset::publishFrames (SamplePosition newAvailable) noexcept
{
    newAvailable = std::clamp<SamplePosition> (newAvailable, 0, length);

    if (newAvailable > available.load (std::memory_order_relaxed))
        available.store (newAvailable, std::memory_order_release);
}

} // namespace samplex::core
