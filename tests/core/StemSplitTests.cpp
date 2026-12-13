#include <catch2/catch_test_macros.hpp>

#include "samplex/core/Fft.h"
#include "samplex/core/StemSplit.h"

#include <cmath>
#include <memory>

using namespace samplex::core;
using namespace samplex::core::stems;

namespace
{
    /** Test network: stem 0 gets the mix, stem 1 half of it, the rest nothing. */
    struct FakeNetwork final : MaskNetwork
    {
        int stems = 4;
        int calls = 0;
        [[nodiscard]] int numStems() const override { return stems; }
        bool run (const std::vector<float>& in, int, int, int, std::vector<std::vector<float>>& out) override
        {
            ++calls;
            out.assign (static_cast<size_t> (stems), std::vector<float> (in.size(), 0.0f));
            out[0] = in;
            for (size_t i = 0; i < in.size(); ++i)
                out[1][i] = 0.5f * in[i];
            return true;
        }
    };

    AudioAssetPtr makeAsset (int channels, SamplePosition length, double rate)
    {
        auto a = std::make_shared<AudioAsset> (AssetId { 1 }, channels, length, rate, std::string {});
        for (int c = 0; c < channels; ++c)
            for (SamplePosition i = 0; i < length; ++i)
            {
                const double t = static_cast<double> (i) / rate;
                a->writePointer (c)[i] = static_cast<float> (0.3 * std::sin (2.0 * fftPi * (220.0 + 110.0 * c) * t)
                                                             + 0.2 * std::sin (2.0 * fftPi * 3150.0 * t) * std::exp (-std::fmod (t, 0.25) * 20.0));
            }
        a->publishFrames (length);
        return a;
    }

    double rmsDiff (const float* a, const float* b, SamplePosition n, SamplePosition skip = 0)
    {
        double s = 0.0;
        for (auto i = skip; i < n - skip; ++i)
            s += (a[i] - b[i]) * (a[i] - b[i]);
        return std::sqrt (s / static_cast<double> (n - 2 * skip));
    }
}

TEST_CASE ("spectral mask separation reconstructs the mix and splits it by the network's ratios", "[stems]")
{
    SpectralSettings s;
    s.bins = 2049; // all bins: nothing muted, so the stems must add up to the mix exactly
    auto net = std::make_unique<FakeNetwork>();
    auto* netPtr = net.get();
    SpectralMaskSeparator sep ("test", { "a", "b", "c", "d" }, std::move (net), s);

    const auto mix = makeAsset (2, 44100 * 13, 44100.0); // more than one 512-frame segment
    const auto r = sep.separate (*mix, AssetId { 100 }, {});
    REQUIRE (r.ok());
    REQUIRE (r.stems.size() == 4);
    CHECK (netPtr->calls == 2);
    CHECK (r.stems[0]->id().value == 100);
    CHECK (r.stems[3]->id().value == 103);

    for (const auto& st : r.stems)
    {
        CHECK (st->lengthInFrames() == mix->lengthInFrames());
        CHECK (st->numChannels() == 2);
        CHECK (st->isComplete());
    }

    // Ratio masks with exponent 2: a = 1 / 1.25, b = 0.25 / 1.25 of the mix; c, d nothing.
    for (int c = 0; c < 2; ++c)
    {
        const auto n = mix->lengthInFrames();
        std::vector<float> sum (static_cast<size_t> (n)), expectA (static_cast<size_t> (n)), expectB (static_cast<size_t> (n));
        for (SamplePosition i = 0; i < n; ++i)
        {
            sum[static_cast<size_t> (i)] = r.stems[0]->channel (c)[i] + r.stems[1]->channel (c)[i] + r.stems[2]->channel (c)[i] + r.stems[3]->channel (c)[i];
            expectA[static_cast<size_t> (i)] = mix->channel (c)[i] / 1.25f;
            expectB[static_cast<size_t> (i)] = mix->channel (c)[i] * 0.25f / 1.25f;
        }
        INFO ("channel " << c);
        CHECK (rmsDiff (sum.data(), mix->channel (c), n) < 1e-4);
        CHECK (rmsDiff (r.stems[0]->channel (c), expectA.data(), n) < 1e-4);
        CHECK (rmsDiff (r.stems[1]->channel (c), expectB.data(), n) < 1e-4);
        double rest = 0.0;
        for (SamplePosition i = 0; i < n; ++i)
            rest = std::max (rest, static_cast<double> (std::abs (r.stems[2]->channel (c)[i])));
        CHECK (rest < 1e-4);
    }
}

TEST_CASE ("other rates and mono go through the model's rate and come back unchanged in length", "[stems]")
{
    SpectralSettings s;
    s.bins = 2049;
    SpectralMaskSeparator sep ("test", { "a", "b", "c", "d" }, std::make_unique<FakeNetwork>(), s);
    const auto mix = makeAsset (1, 48000 * 3, 48000.0);
    const auto r = sep.separate (*mix, AssetId { 7 }, {});
    REQUIRE (r.ok());
    CHECK (r.stems[0]->numChannels() == 1);
    CHECK (r.stems[0]->sampleRate() == 48000.0);
    CHECK (r.stems[0]->lengthInFrames() == mix->lengthInFrames());
    std::vector<float> expect (static_cast<size_t> (mix->lengthInFrames()));
    for (size_t i = 0; i < expect.size(); ++i)
        expect[i] = mix->channel (0)[i] / 1.25f;
    // Two resampling passes (48k -> 44.1k -> 48k): small error, edges skipped.
    CHECK (rmsDiff (r.stems[0]->channel (0), expect.data(), mix->lengthInFrames(), 200) < 2e-3);
}

TEST_CASE ("separation can be cancelled and reports progress", "[stems]")
{
    SpectralMaskSeparator sep ("test", { "a", "b", "c", "d" }, std::make_unique<FakeNetwork>());
    const auto mix = makeAsset (2, 44100 * 2, 44100.0);
    float last = 0.0f;
    int calls = 0;
    Progress p { [&] (float v) { CHECK (v >= last); last = v; return ++calls < 3; } };
    const auto r = sep.separate (*mix, AssetId { 1 }, p);
    CHECK (r.error == "cancelled");
    CHECK (r.stems.empty());

    Progress full { [&] (float v) { last = v; return true; } };
    CHECK (sep.separate (*mix, AssetId { 1 }, full).ok());
    CHECK (last > 0.99f);
}

TEST_CASE ("resampling keeps frequency and level", "[stems]")
{
    std::vector<float> x (48000);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float> (0.5 * std::sin (2.0 * fftPi * 1000.0 * static_cast<double> (i) / 48000.0));
    const auto y = resample (x.data(), x.size(), 48000.0, 44100.0);
    REQUIRE (y.size() == 44100);
    double maxErr = 0.0;
    for (size_t i = 200; i + 200 < y.size(); ++i)
        maxErr = std::max (maxErr, std::abs (y[i] - 0.5 * std::sin (2.0 * fftPi * 1000.0 * static_cast<double> (i) / 44100.0)));
    INFO ("max error " << maxErr);
    CHECK (maxErr < 1e-3);
}
