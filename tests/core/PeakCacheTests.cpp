#include <catch2/catch_test_macros.hpp>

#include "samplex/core/AudioAsset.h"
#include "samplex/core/PeakCache.h"

#include <algorithm>
#include <cmath>
#include <random>

using namespace samplex::core;

namespace
{
    void fillRandom (AudioAsset& a, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);

        for (int ch = 0; ch < a.numChannels(); ++ch)
            for (SamplePosition i = 0; i < a.lengthInFrames(); ++i)
                a.writePointer (ch)[i] = dist (rng);
    }

    MinMax bruteForce (const AudioAsset& a, int ch, SamplePosition s, SamplePosition e)
    {
        MinMax m { 1e9f, -1e9f };
        for (auto i = s; i < e; ++i)
        {
            m.min = std::min (m.min, a.channel (ch)[i]);
            m.max = std::max (m.max, a.channel (ch)[i]);
        }
        return m;
    }

    void checkAgainstBruteForce (const AudioAsset& a, const PeakCache& cache, SourceRange r, int pixels)
    {
        std::vector<MinMax> out;

        for (int ch = 0; ch < a.numChannels(); ++ch)
        {
            cache.query (ch, r, pixels, out);
            REQUIRE (out.size() == static_cast<size_t> (pixels));
            const double fpp = static_cast<double> (r.length()) / pixels;

            for (int px = 0; px < pixels; ++px)
            {
                auto s = r.start + static_cast<SamplePosition> (px * fpp);
                auto e = std::max (r.start + static_cast<SamplePosition> ((px + 1) * fpp), s + 1);
                const auto expected = bruteForce (a, ch, s, std::min (e, a.lengthInFrames()));
                CHECK (out[static_cast<size_t> (px)].min == expected.min);
                CHECK (out[static_cast<size_t> (px)].max == expected.max);
            }
        }
    }
}

TEST_CASE ("peak cache is exact at every zoom level", "[peaks]")
{
    AudioAsset a (AssetId { 1 }, 2, 100'003, 44100.0, {});
    fillRandom (a, 42);
    a.publishFrames (a.lengthInFrames());

    PeakCache cache (a);
    REQUIRE (cache.update());
    CHECK (cache.framesCovered() == a.lengthInFrames());
    CHECK (cache.numLevels() > 3);

    checkAgainstBruteForce (a, cache, { 0, a.lengthInFrames() }, 1000); // overview (~100 frames/px)
    checkAgainstBruteForce (a, cache, { 0, a.lengthInFrames() }, 37);   // very coarse
    checkAgainstBruteForce (a, cache, { 12'345, 12'345 + 5000 }, 800);  // mid zoom
    checkAgainstBruteForce (a, cache, { 99'000, 100'003 }, 2000);       // more pixels than frames
}

TEST_CASE ("peak cache builds incrementally while loading", "[peaks]")
{
    AudioAsset a (AssetId { 1 }, 1, 10'000, 48000.0, {});
    fillRandom (a, 7);

    PeakCache cache (a);
    CHECK_FALSE (cache.update()); // nothing published yet

    a.publishFrames (3000);
    REQUIRE (cache.update());
    CHECK (cache.framesCovered() == (3000 / PeakCache::baseBlockSize) * PeakCache::baseBlockSize);

    std::vector<MinMax> out;
    cache.query (0, { 0, 10'000 }, 100, out);
    CHECK (out.back().min == 0.0f); // not loaded yet: empty, never invented
    CHECK (out.back().max == 0.0f);

    a.publishFrames (10'000);
    REQUIRE (cache.update());
    CHECK (cache.framesCovered() == 10'000);
    checkAgainstBruteForce (a, cache, { 0, 10'000 }, 100);
    checkAgainstBruteForce (a, cache, { 0, 10'000 }, 333);
}

TEST_CASE ("peak cache handles a silent and a tiny asset", "[peaks]")
{
    AudioAsset tiny (AssetId { 1 }, 1, 3, 44100.0, {});
    tiny.writePointer (0)[1] = 0.25f;
    tiny.publishFrames (3);
    PeakCache cache (tiny);
    REQUIRE (cache.update());
    std::vector<MinMax> out;
    cache.query (0, { 0, 3 }, 3, out);
    CHECK (out[1].max == 0.25f);
    cache.query (5, { 0, 3 }, 3, out); // invalid channel → empty, no crash
    CHECK (out[0].max == 0.0f);
}
