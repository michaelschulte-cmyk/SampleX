#include "samplex/core/PeakCache.h"
#include "samplex/core/AudioAsset.h"

#include <algorithm>
#include <limits>

namespace samplex::core
{

namespace
{
    MinMax merge (MinMax a, MinMax b) noexcept { return { std::min (a.min, b.min), std::max (a.max, b.max) }; }

    constexpr MinMax emptyMinMax { std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest() };
}

PeakCache::PeakCache (const AudioAsset& a) : asset (a)
{
    const auto length = asset.lengthInFrames();
    const auto numChannels = static_cast<size_t> (asset.numChannels());

    for (SamplePosition blockSize = baseBlockSize; ; blockSize *= levelFactor)
    {
        Level level;
        level.blockSize = static_cast<int> (blockSize);
        const auto numBlocks = static_cast<size_t> ((length + blockSize - 1) / blockSize);
        level.channels.assign (numChannels, std::vector<MinMax> (numBlocks));
        levels.push_back (std::move (level));

        if (numBlocks <= 1 || blockSize > (std::numeric_limits<int>::max() / levelFactor))
            break;
    }
}

bool PeakCache::update()
{
    const auto available = asset.framesAvailable();
    const auto length = asset.lengthInFrames();

    // Only complete blocks are cached, except for the very last block of the file.
    auto computeEnd = [&] (SamplePosition blockSize)
    {
        return available >= length ? length : (available / blockSize) * blockSize;
    };

    const auto newCovered = computeEnd (baseBlockSize);

    if (newCovered <= covered)
        return false;

    const auto numChannels = asset.numChannels();

    // Level 0 from raw samples.
    {
        auto& level0 = levels.front();
        const SamplePosition firstBlock = covered / baseBlockSize;
        const SamplePosition lastBlock = (newCovered + baseBlockSize - 1) / baseBlockSize;

        for (int ch = 0; ch < numChannels; ++ch)
            for (auto b = firstBlock; b < lastBlock; ++b)
            {
                const auto start = b * baseBlockSize;
                const auto end = std::min<SamplePosition> (start + baseBlockSize, newCovered);
                level0.channels[static_cast<size_t> (ch)][static_cast<size_t> (b)] = rawMinMax (ch, start, end);
            }
    }

    // Higher levels from the level below.
    for (size_t li = 1; li < levels.size(); ++li)
    {
        auto& level = levels[li];
        const auto& below = levels[li - 1];
        const SamplePosition blockSize = level.blockSize;
        const SamplePosition firstBlock = covered / blockSize;
        const SamplePosition levelEnd = computeEnd (blockSize);
        const SamplePosition lastBlock = (levelEnd + blockSize - 1) / blockSize;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto& src = below.channels[static_cast<size_t> (ch)];
            auto& dst = level.channels[static_cast<size_t> (ch)];

            for (auto b = firstBlock; b < lastBlock && b < static_cast<SamplePosition> (dst.size()); ++b)
            {
                MinMax m = emptyMinMax;
                const auto childStart = static_cast<size_t> (b * levelFactor);

                for (size_t c = childStart; c < childStart + levelFactor && c < src.size(); ++c)
                    m = merge (m, src[c]);

                dst[static_cast<size_t> (b)] = m;
            }
        }
    }

    covered = newCovered;
    return true;
}

MinMax PeakCache::rawMinMax (int channel, SamplePosition start, SamplePosition end) const
{
    const float* data = asset.channel (channel);
    MinMax m = emptyMinMax;

    for (auto i = start; i < end; ++i)
    {
        const float v = data[i];
        m.min = std::min (m.min, v);
        m.max = std::max (m.max, v);
    }

    return start < end ? m : MinMax {};
}

MinMax PeakCache::levelMinMax (const Level& level, int channel, SamplePosition start, SamplePosition end) const
{
    // Blocks fully inside [start, end) come from the level, partial edges from raw samples
    // so that min/max is exact for every pixel.
    const SamplePosition bs = level.blockSize;
    const SamplePosition firstFull = (start + bs - 1) / bs;
    const SamplePosition lastFull = end / bs; // exclusive

    if (firstFull >= lastFull)
        return rawMinMax (channel, start, end);

    MinMax m = emptyMinMax;
    const auto& blocks = level.channels[static_cast<size_t> (channel)];

    for (auto b = firstFull; b < lastFull; ++b)
        m = merge (m, blocks[static_cast<size_t> (b)]);

    if (start < firstFull * bs)
        m = merge (m, rawMinMax (channel, start, firstFull * bs));

    if (lastFull * bs < end)
        m = merge (m, rawMinMax (channel, lastFull * bs, end));

    return m;
}

void PeakCache::query (int channel, SourceRange range, int numPixels, std::vector<MinMax>& out) const
{
    out.assign (static_cast<size_t> (std::max (0, numPixels)), MinMax {});

    if (numPixels <= 0 || range.isEmpty() || channel < 0 || channel >= asset.numChannels())
        return;

    const double framesPerPixel = static_cast<double> (range.length()) / numPixels;

    // Finest level whose block size does not exceed one pixel's worth of frames.
    const Level* level = nullptr;

    for (const auto& l : levels)
        if (l.blockSize <= framesPerPixel)
            level = &l;

    for (int px = 0; px < numPixels; ++px)
    {
        auto start = range.start + static_cast<SamplePosition> (px * framesPerPixel);
        auto end = range.start + static_cast<SamplePosition> ((px + 1) * framesPerPixel);
        end = std::max (end, start + 1);

        start = std::clamp<SamplePosition> (start, 0, covered);
        end = std::clamp<SamplePosition> (end, 0, covered);

        if (start >= end)
            continue;

        out[static_cast<size_t> (px)] = level != nullptr ? levelMinMax (*level, channel, start, end)
                                                         : rawMinMax (channel, start, end);
    }
}

} // namespace samplex::core
