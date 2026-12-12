#include <catch2/catch_test_macros.hpp>

#include "samplex/core/SmartCut.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace samplex::core;

// SmartCut measurements (Phase 9). Signals are synthetic with known hit positions, so the
// error is measured exactly. Real recordings (reverb, overlapping notes) will be harder.

namespace
{
    constexpr double pi = 3.14159265358979323846;

    struct Lcg
    {
        std::uint32_t s = 1;
        float next() { s = s * 1664525u + 1013904223u; return static_cast<float> (s >> 8) / 8388608.0f - 1.0f; }
    };

    AudioAssetPtr makeAsset (const std::vector<float>& x, double rate)
    {
        const auto len = static_cast<SamplePosition> (x.size());
        auto a = std::make_shared<AudioAsset> (AssetId { 1 }, 1, len, rate, std::string {});
        std::copy (x.begin(), x.end(), a->writePointer (0));
        a->publishFrames (len);
        return a;
    }

    /** Decaying noise + tone hits at the given positions over a -60 dB noise floor. */
    std::vector<float> drumLoop (const std::vector<SamplePosition>& hits, SamplePosition length, double rate, std::vector<float> gains = {})
    {
        std::vector<float> x (static_cast<size_t> (length));
        Lcg rng;
        for (auto& v : x)
            v = 0.001f * rng.next();

        for (size_t h = 0; h < hits.size(); ++h)
        {
            const float g = h < gains.size() ? gains[h] : 0.8f;
            for (SamplePosition i = 0; hits[h] + i < length && i < static_cast<SamplePosition> (rate * 0.2); ++i)
            {
                const auto env = static_cast<float> (std::exp (-static_cast<double> (i) / (rate * 0.03)));
                const auto tone = static_cast<float> (std::sin (2.0 * pi * 80.0 * static_cast<double> (i) / rate));
                x[static_cast<size_t> (hits[h] + i)] += g * env * (0.6f * rng.next() + 0.4f * tone);
            }
        }
        return x;
    }
}

TEST_CASE ("SmartCut finds every hit of a synthetic loop close to the sample", "[smartcut]")
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto beat = static_cast<SamplePosition> (rate * 0.25);   // 16ths at 60 bpm
        std::vector<SamplePosition> hits;
        for (int i = 0; i < 8; ++i)
            hits.push_back (static_cast<SamplePosition> (rate * 0.05) + i * beat + (i % 3) * 37);   // irregular offsets

        const auto asset = makeAsset (drumLoop (hits, beat * 9, rate), rate);
        SmartCutSettings s;
        s.snapToZeroCrossing = false;
        const auto onsets = SmartCut::findOnsets (*asset, { 0, asset->lengthInFrames() }, s);

        REQUIRE (onsets.size() == hits.size());

        SamplePosition worstEarly = 0, worstLate = 0;
        for (size_t i = 0; i < hits.size(); ++i)
        {
            const auto err = onsets[i] - hits[i];
            worstEarly = std::min (worstEarly, err);
            worstLate = std::max (worstLate, err);
        }

        std::printf ("SmartCut @%.0f Hz: worst early %lld, worst late %lld samples\n", rate,
                     static_cast<long long> (worstEarly), static_cast<long long> (worstLate));

        // A cut must not land in the attack (would click and lose the transient) ...
        CHECK (worstLate <= 2);
        // ... and not more than 2 ms before it.
        CHECK (worstEarly >= -static_cast<SamplePosition> (rate * 0.002));
    }
}

TEST_CASE ("SmartCut sensitivity: quiet hits only at high sensitivity", "[smartcut]")
{
    const double rate = 48000.0;
    const std::vector<SamplePosition> hits { 4800, 16800, 28800, 40800 };
    const auto asset = makeAsset (drumLoop (hits, 52800, rate, { 0.8f, 0.03f, 0.8f, 0.03f }), rate);

    SmartCutSettings low;
    low.sensitivity = 0.0f;
    SmartCutSettings high;
    high.sensitivity = 1.0f;

    const auto few = SmartCut::findOnsets (*asset, { 0, asset->lengthInFrames() }, low);
    const auto many = SmartCut::findOnsets (*asset, { 0, asset->lengthInFrames() }, high);

    CHECK (few.size() == 2);
    CHECK (many.size() == 4);
}

TEST_CASE ("SmartCut finds nothing in a steady tone or silence", "[smartcut]")
{
    const double rate = 48000.0;
    std::vector<float> tone (48000);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.5f * static_cast<float> (std::sin (2.0 * pi * 440.0 * static_cast<double> (i) / rate));

    // Fade in over 10 ms. The start of the tone itself is a legitimate onset; after it, a steady
    // tone must not produce any cut.
    for (size_t i = 0; i < 480; ++i)
        tone[i] *= static_cast<float> (i) / 480.0f;

    const auto toneAsset = makeAsset (tone, rate);
    const auto toneOnsets = SmartCut::findOnsets (*toneAsset, { 0, 48000 }, { 1.0f });
    CHECK (toneOnsets.size() <= 1);
    for (const auto o : toneOnsets)
        CHECK (o < 480);

    // Inside the steady part nothing is found.
    CHECK (SmartCut::findOnsets (*toneAsset, { 4800, 48000 }, { 1.0f }).empty());

    const auto silent = makeAsset (std::vector<float> (48000, 0.0f), rate);
    CHECK (SmartCut::findOnsets (*silent, { 0, 48000 }, {}).empty());
}

TEST_CASE ("SmartCut respects the range and the minimum gap", "[smartcut]")
{
    const double rate = 48000.0;
    const std::vector<SamplePosition> hits { 4800, 6000, 24000, 36000 };   // 2nd is 25 ms after the 1st
    const auto asset = makeAsset (drumLoop (hits, 48000, rate), rate);

    SmartCutSettings s;
    s.minGapMs = 60.0;
    const auto all = SmartCut::findOnsets (*asset, { 0, 48000 }, s);
    CHECK (all.size() == 3);

    const auto part = SmartCut::findOnsets (*asset, { 20000, 30000 }, s);
    REQUIRE (part.size() == 1);
    CHECK (part[0] >= 20000);
    CHECK (part[0] < 30000);
}

TEST_CASE ("SmartCut zero-crossing snap lands on a sign change", "[smartcut]")
{
    const double rate = 48000.0;
    std::vector<float> x (4800);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float> (std::sin (2.0 * pi * 100.0 * (static_cast<double> (i) + 0.5) / rate));
    const auto asset = makeAsset (x, rate);

    // Zero crossings of sin at 100 Hz / 48 kHz are every 240 samples.
    const auto snapped = SmartCut::snapToZeroCrossing (*asset, 250, 48);
    CHECK (snapped == 240);
    // Too far away: position is kept.
    CHECK (SmartCut::snapToZeroCrossing (*asset, 360, 10) == 360);
}

TEST_CASE ("SmartCut grid cuts are exact", "[smartcut]")
{
    const auto eq = SmartCut::equalCuts ({ 1000, 2000 }, 4);
    CHECK (eq == std::vector<SamplePosition> { 1250, 1500, 1750 });

    // 1 beat at 120 bpm, 48 kHz = 24000 samples.
    const auto bc = SmartCut::beatCuts ({ 0, 96000 }, 48000.0, 120.0, 1.0);
    CHECK (bc == std::vector<SamplePosition> { 24000, 48000, 72000 });

    CHECK (SmartCut::beatCuts ({ 0, 96000 }, 48000.0, 0.0, 1.0).empty());

    const auto ranges = SmartCut::cutsToRanges ({ 0, 1000 }, { 500, 10, 990, 250 }, 64);
    REQUIRE (ranges.size() == 3);
    CHECK (ranges[0].start == 0);
    CHECK (ranges[0].end == 250);
    CHECK (ranges[1].end == 500);
    CHECK (ranges[2].end == 1000);
}

TEST_CASE ("SmartCut analysis time for three minutes of audio", "[smartcut][benchmark]")
{
    const double rate = 48000.0;
    const auto len = static_cast<SamplePosition> (rate * 180.0);
    std::vector<SamplePosition> hits;
    for (SamplePosition p = 2400; p < len - 12000; p += 12000)
        hits.push_back (p);
    const auto asset = makeAsset (drumLoop (hits, len, rate), rate);

    const auto t0 = std::chrono::steady_clock::now();
    const auto onsets = SmartCut::findOnsets (*asset, { 0, len }, {});
    const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();

    WARN ("SmartCut: 180 s mono at 48 kHz analysed in " << ms << " ms, " << onsets.size() << " onsets (" << hits.size() << " hits)");
    CHECK (onsets.size() == hits.size());
}
