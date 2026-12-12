#pragma once

#include "samplex/core/SourceRange.h"

#include <cstdint>
#include <vector>

namespace samplex::core
{

class AudioAsset;

struct MinMax
{
    float min = 0.0f;
    float max = 0.0f;
};

/** Multi-resolution min/max overview of an asset for waveform drawing.

    Level 0 summarises blocks of `baseBlockSize` frames; each further level halves the
    resolution again (x4). Queries pick the finest level that is still coarser than one
    pixel and fall back to raw samples when zoomed in further, so the drawing is always
    derived from real audio data and stays exact at sample level.

    Built incrementally on a background thread while the asset is loading
    (update() reads only frames that are already published). Not real-time safe. */
class PeakCache
{
public:
    static constexpr int baseBlockSize = 64;
    static constexpr int levelFactor = 4;

    explicit PeakCache (const AudioAsset& asset);

    /** Extends the cache with newly published frames. Returns true if anything changed. */
    bool update();

    /** Frames covered by the cache so far. */
    [[nodiscard]] SamplePosition framesCovered() const noexcept { return covered; }

    /** Computes one min/max pair per output pixel for the given source range and channel.
        Pixels beyond the loaded data are returned as {0, 0}. */
    void query (int channel, SourceRange range, int numPixels, std::vector<MinMax>& out) const;

    [[nodiscard]] int numLevels() const noexcept { return static_cast<int> (levels.size()); }

private:
    struct Level
    {
        int blockSize = 0;
        std::vector<std::vector<MinMax>> channels; // [channel][block]
    };

    MinMax rawMinMax (int channel, SamplePosition start, SamplePosition end) const;
    MinMax levelMinMax (const Level& level, int channel, SamplePosition start, SamplePosition end) const;

    const AudioAsset& asset;
    std::vector<Level> levels;
    SamplePosition covered = 0;
};

} // namespace samplex::core
