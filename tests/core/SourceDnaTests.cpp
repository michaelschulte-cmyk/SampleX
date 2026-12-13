#include <catch2/catch_test_macros.hpp>

#include "samplex/core/SourceDna.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace samplex::core;

// Source DNA measurements. They check that each medium does what docs/SOURCE_DNA.md says it
// does. They do not show that a medium sounds like a particular machine or record.

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double rate = 48000.0;

    AudioAssetPtr makeTones (std::initializer_list<std::pair<double, float>> tones, double seconds, bool stereo = true, float sideAmp = 0.0f, double sideHz = 60.0)
    {
        const auto len = static_cast<SamplePosition> (rate * seconds);
        auto a = std::make_shared<AudioAsset> (AssetId { 1 }, stereo ? 2 : 1, len, rate, std::string {});
        for (SamplePosition i = 0; i < len; ++i)
        {
            double v = 0.0;
            for (const auto& [f, amp] : tones)
                v += amp * std::sin (2.0 * pi * f * static_cast<double> (i) / rate);
            const double s = sideAmp * std::sin (2.0 * pi * sideHz * static_cast<double> (i) / rate);
            a->writePointer (0)[i] = static_cast<float> (v + s);
            if (stereo)
                a->writePointer (1)[i] = static_cast<float> (v - s);
        }
        a->publishFrames (len);
        return a;
    }

    double levelDb (const float* x, size_t n, double freq)
    {
        double re = 0.0, im = 0.0, wsum = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (n - 1));
            const double ph = 2.0 * pi * freq * static_cast<double> (i) / rate;
            re += w * x[i] * std::cos (ph);
            im -= w * x[i] * std::sin (ph);
            wsum += w;
        }
        return 20.0 * std::log10 (std::max (2.0 * std::sqrt (re * re + im * im) / wsum, 1e-12));
    }

    /** Level of a tone in the middle second of channel ch. */
    double mid (const AudioAsset& a, double freq, int ch = 0)
    {
        const auto n = static_cast<size_t> (rate);
        const auto start = static_cast<size_t> (a.lengthInFrames()) / 2 - n / 2;
        return levelDb (a.channel (ch) + start, n, freq);
    }

    double rmsDb (const AudioAsset& a, int ch = 0)
    {
        double s = 0.0;
        for (SamplePosition i = 0; i < a.lengthInFrames(); ++i)
            s += static_cast<double> (a.channel (ch)[i]) * a.channel (ch)[i];
        return 10.0 * std::log10 (std::max (1e-24, s / static_cast<double> (a.lengthInFrames())));
    }

    /** Peak deviation of the instantaneous frequency of a sine (zero-crossing periods), in %. */
    double pitchWobblePercent (const AudioAsset& a, double freq)
    {
        std::vector<double> crossings;
        const float* x = a.channel (0);
        for (SamplePosition i = static_cast<SamplePosition> (rate * 0.5); i + 1 < a.lengthInFrames() - static_cast<SamplePosition> (rate * 0.5); ++i)
            if (x[i] <= 0.0f && x[i + 1] > 0.0f)
                crossings.push_back (static_cast<double> (i) + x[i] / (x[i] - x[i + 1]));
        double lo = 1e9, hi = 0.0;
        const int span = 20; // periods per measurement
        for (size_t k = span; k < crossings.size(); k += span)
        {
            const double f = span * rate / (crossings[k] - crossings[k - span]);
            lo = std::min (lo, f);
            hi = std::max (hi, f);
        }
        return 100.0 * (hi - lo) / (2.0 * freq);
    }

    MediaDna dna (MediaType t, float noise = 0.0f, float wear = 0.0f)
    {
        MediaDna d;
        d.type = t;
        d.noise = noise;
        d.wear = wear;
        return d;
    }
}

TEST_CASE ("Source DNA keeps length, rate and channels, and is reproducible", "[sourcedna]")
{
    const auto src = makeTones ({ { 1000.0, 0.3f } }, 2.0);
    for (auto t : { MediaType::vinyl, MediaType::reel, MediaType::cassette })
    {
        const auto a = media::render (*src, dna (t, 0.5f, 0.5f), AssetId { 7 });
        REQUIRE (a != nullptr);
        CHECK (a->lengthInFrames() == src->lengthInFrames());
        CHECK (a->sampleRate() == rate);
        CHECK (a->numChannels() == 2);
        CHECK (a->isComplete());
        const auto b = media::render (*src, dna (t, 0.5f, 0.5f), AssetId { 8 });
        bool same = true;
        for (SamplePosition i = 0; i < a->lengthInFrames() && same; ++i)
            same = a->channel (1)[i] == b->channel (1)[i];
        CHECK (same);
    }
    // The source itself is untouched (non-destructive).
    CHECK (std::abs (mid (*src, 1000.0) - 20.0 * std::log10 (0.3)) < 0.1);
}

TEST_CASE ("Source DNA is level matched", "[sourcedna]")
{
    const auto src = makeTones ({ { 220.0, 0.25f }, { 1000.0, 0.15f }, { 4000.0, 0.05f } }, 3.0);
    const double ref = rmsDb (*src);
    for (auto t : { MediaType::vinyl, MediaType::reel, MediaType::cassette })
    {
        auto d = dna (t);
        d.driveDb = 9.0f;
        const auto a = media::render (*src, d, AssetId { 7 });
        std::printf ("%-9s level %+.2f dB\n", media::info (t).name, rmsDb (*a) - ref);
        CHECK (std::abs (rmsDb (*a) - ref) < 1.0);
    }
}

TEST_CASE ("the media differ where they should", "[sourcedna]")
{
    // Quiet tones (no saturation) for the frequency response, one second each in the middle.
    const auto tones = makeTones ({ { 45.0, 0.02f }, { 1000.0, 0.02f }, { 12000.0, 0.02f } }, 3.0);
    struct R { double bump, top; };
    auto measure = [&] (MediaDna d)
    {
        d.wow = 0.0f;
        const auto a = media::render (*tones, d, AssetId { 7 });
        R r { mid (*a, 45.0) - mid (*a, 1000.0), mid (*a, 12000.0) - mid (*a, 1000.0) };
        return r;
    };
    auto reel7 = dna (MediaType::reel); reel7.tapeSpeed = 0;
    auto reel15 = dna (MediaType::reel);
    auto reel30 = dna (MediaType::reel); reel30.tapeSpeed = 2;
    const auto r7 = measure (reel7), r15 = measure (reel15), r30 = measure (reel30);
    const auto cas = measure (dna (MediaType::cassette));
    const auto vin = measure (dna (MediaType::vinyl));
    std::printf ("45 Hz / 12 kHz vs 1 kHz: reel 7.5 %+.1f/%+.1f, 15 %+.1f/%+.1f, 30 %+.1f/%+.1f, cassette %+.1f/%+.1f, vinyl %+.1f/%+.1f\n",
                 r7.bump, r7.top, r15.bump, r15.top, r30.bump, r30.top, cas.bump, cas.top, vin.bump, vin.top);

    CHECK (r15.bump > 1.5);           // head bump at 15 ips sits near 55 Hz
    CHECK (r7.top < r15.top - 0.5);   // slower tape: more high-frequency loss
    CHECK (r30.top > -1.0);           // 30 ips: flat top
    CHECK (cas.top < r15.top - 4.0);  // cassette: far narrower band
    CHECK (vin.top > cas.top + 3.0);
}

TEST_CASE ("tape compresses the highs first", "[sourcedna]")
{
    // Gain of a tone loud minus quiet (level matching off): with pre-emphasis before the
    // saturation, a high tone compresses earlier than a low one at the same level.
    auto compression = [] (MediaType t, double f)
    {
        auto d = dna (t);
        d.wow = 0.0f;
        d.levelMatch = false;
        const auto quiet = media::render (*makeTones ({ { f, 0.005f } }, 2.0, false), d, AssetId { 7 });
        const auto loud = media::render (*makeTones ({ { f, 0.5f } }, 2.0, false), d, AssetId { 7 });
        return (mid (*loud, f) - 20.0 * std::log10 (0.5)) - (mid (*quiet, f) - 20.0 * std::log10 (0.005));
    };
    for (auto t : { MediaType::cassette, MediaType::reel })
    {
        const double low = compression (t, 500.0), high = compression (t, 8000.0);
        std::printf ("%-9s compression at -6 dBFS: 500 Hz %.1f dB, 8 kHz %.1f dB\n", media::info (t).name, low, high);
        CHECK (high < low - 1.5);
    }
    CHECK (compression (MediaType::cassette, 8000.0) < compression (MediaType::reel, 8000.0) - 2.0);
}

TEST_CASE ("wow and flutter: cassette wobbles more than reel, wow 0 is steady", "[sourcedna]")
{
    const auto src = makeTones ({ { 1000.0, 0.2f } }, 6.0, false);
    auto steady = dna (MediaType::reel); steady.wow = 0.0f;
    auto reel = dna (MediaType::reel); reel.wow = 1.0f;
    auto cas = dna (MediaType::cassette); cas.wow = 1.0f;
    auto vin = dna (MediaType::vinyl); vin.wow = 1.0f;
    const double w0 = pitchWobblePercent (*media::render (*src, steady, AssetId { 7 }), 1000.0);
    const double wr = pitchWobblePercent (*media::render (*src, reel, AssetId { 7 }), 1000.0);
    const double wc = pitchWobblePercent (*media::render (*src, cas, AssetId { 7 }), 1000.0);
    const double wv = pitchWobblePercent (*media::render (*src, vin, AssetId { 7 }), 1000.0);
    std::printf ("pitch wobble (peak, %%): steady %.3f, reel %.3f, cassette %.3f, vinyl %.3f\n", w0, wr, wc, wv);
    CHECK (w0 < 0.01);
    CHECK (wr > w0);
    CHECK (wc > 2.0 * wr);
    CHECK (wv > wr);
}

TEST_CASE ("noise and wear are separate controls", "[sourcedna]")
{
    const auto silence = makeTones ({}, 3.0);
    for (auto t : { MediaType::vinyl, MediaType::reel, MediaType::cassette })
    {
        const auto none = media::render (*silence, dna (t, 0.0f, 0.0f), AssetId { 7 });
        const auto noisy = media::render (*silence, dna (t, 1.0f, 0.0f), AssetId { 7 });
        std::printf ("%-9s noise floor: off %.1f dB, full %.1f dB\n", media::info (t).name, rmsDb (*none), rmsDb (*noisy));
        CHECK (rmsDb (*none) < -200.0);
        CHECK (rmsDb (*noisy) > -70.0);
        CHECK (rmsDb (*noisy) < -30.0);
    }

    // Vinyl wear adds crackle without any noise setting.
    const auto worn = media::render (*silence, dna (MediaType::vinyl, 0.0f, 1.0f), AssetId { 7 });
    float peak = 0.0f;
    for (SamplePosition i = 0; i < worn->lengthInFrames(); ++i)
        peak = std::max (peak, std::abs (worn->channel (0)[i]));
    CHECK (peak > 0.005f);

    // Cassette wear: dropouts dip the level of a steady tone.
    const auto tone = makeTones ({ { 1000.0, 0.3f } }, 6.0, false);
    auto worn2 = dna (MediaType::cassette, 0.0f, 1.0f);
    worn2.wow = 0.0f;
    const auto dropped = media::render (*tone, worn2, AssetId { 7 });
    double minRms = 1.0;
    for (SamplePosition s = 4800; s + 480 < dropped->lengthInFrames() - 4800; s += 240)
    {
        double e = 0.0;
        for (int i = 0; i < 480; ++i) e += static_cast<double> (dropped->channel (0)[s + i]) * dropped->channel (0)[s + i];
        minRms = std::min (minRms, std::sqrt (e / 480.0));
    }
    CHECK (20.0 * std::log10 (minRms / (0.3 / std::sqrt (2.0))) < -1.5);
}

TEST_CASE ("vinyl sums the low end to mono", "[sourcedna]")
{
    // Side signal (L and R out of phase): at 40 Hz mostly removed by the cut, at 1 kHz kept.
    auto d = dna (MediaType::vinyl);
    d.wow = 0.0f;
    d.levelMatch = false;
    d.character = 0.6f;
    const auto low = media::render (*makeTones ({}, 3.0, true, 0.1f, 40.0), d, AssetId { 7 });
    const auto high = media::render (*makeTones ({}, 3.0, true, 0.1f, 1000.0), d, AssetId { 7 });
    const double lowSide = mid (*low, 40.0) - 20.0 * std::log10 (0.1);
    const double highSide = mid (*high, 1000.0) - 20.0 * std::log10 (0.1);
    std::printf ("vinyl side signal: 40 Hz %.1f dB, 1 kHz %.1f dB\n", lowSide, highSide);
    CHECK (lowSide < -8.0);
    CHECK (std::abs (highSide) < 1.5);
}
