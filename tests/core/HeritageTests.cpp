#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/Heritage.h"
#include "samplex/core/VoiceEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using namespace samplex::core;
using Catch::Matchers::WithinAbs;

// Heritage measurements (Phase 10). They check that the models do what HERITAGE.md says they
// do (rates, quantisation, filters, images). They do not show that a model sounds like the
// original machine: no hardware was measured.

namespace
{
    constexpr double pi = 3.14159265358979323846;

    AudioAssetPtr makeSine (double freq, double rate, double seconds, float amp = 0.5f, AssetId id = AssetId { 1 })
    {
        const auto len = static_cast<SamplePosition> (rate * seconds);
        auto a = std::make_shared<AudioAsset> (id, 1, len, rate, std::string {});
        for (SamplePosition i = 0; i < len; ++i)
            a->writePointer (0)[i] = amp * static_cast<float> (std::sin (2.0 * pi * freq * static_cast<double> (i) / rate));
        a->publishFrames (len);
        return a;
    }

    /** Level of one frequency in dB relative to a full-scale sine (Goertzel, Hann window). */
    double levelDb (const float* x, size_t n, double freq, double rate)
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
        const double amp = 2.0 * std::sqrt (re * re + im * im) / wsum;
        return 20.0 * std::log10 (std::max (amp, 1e-12));
    }

    double levelDb (const std::vector<float>& x, double freq, double rate) { return levelDb (x.data(), x.size(), freq, rate); }

    double asDb (const AudioAsset& a, double freq)
    {
        return levelDb (a.channel (0), static_cast<size_t> (a.lengthInFrames()), freq, a.sampleRate());
    }

    /** Plays a print through the voice engine (one-shot), returns the left output. */
    std::vector<float> playPrint (const heritage::Print& print, const HeritageDna& dna, double outRate, float semitones, double seconds)
    {
        InstrumentSnapshot s;
        s.sources.push_back ({ print.asset->id(), print.asset });
        PlayableCue c;
        c.id = CueId { 1 };
        c.source = print.asset->id();
        c.range = { 0, print.asset->lengthInFrames() };
        c.playback.mode = PlayMode::oneShot;
        c.playback.midiNote = 60;
        c.playback.pitchSemitones = semitones;
        c.playback.attackMs = 0.5f;
        c.playback.heritage = dna;
        c.heritagePrint = true;
        c.displaySource = AssetId { 1 };
        c.displayScale = 1.0 / print.framesPerSourceFrame;
        s.cues.push_back (c);
        s.rebuildNoteMap();

        VoiceEngine e;
        e.prepare (outRate);
        e.noteOn (&s, 1, 60, 1.0f);

        std::vector<float> out;
        std::vector<float> l (512), r (512);
        while (out.size() < static_cast<size_t> (seconds * outRate))
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            float* p[2] { l.data(), r.data() };
            e.render (&s, p, 2, 512);
            out.insert (out.end(), l.begin(), l.end());
        }
        return out;
    }

    std::vector<float> middle (const std::vector<float>& x, double rate, double seconds = 0.25)
    {
        const auto n = static_cast<size_t> (rate * seconds);
        const auto start = x.size() / 2 - n / 2;
        return { x.begin() + static_cast<long> (start), x.begin() + static_cast<long> (start + n) };
    }
}

TEST_CASE ("linear quantiser: 12 bit grid and noise floor", "[heritage]")
{
    // Every output is on the 12-bit grid.
    for (float x = -1.0f; x <= 1.0f; x += 0.001237f)
    {
        const float q = heritage::quantise (x, 12, HeritageQuantizer::linear);
        CHECK_THAT (q * 2048.0f, WithinAbs (std::round (q * 2048.0f), 1e-3));
        CHECK (std::abs (q - x) <= 0.5f / 2048.0f + 1e-6f);
    }

    // Full-scale sine SNR, theory 6.02 * 12 + 1.76 = 74.0 dB.
    const int n = 48000;
    double sig = 0.0, err = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const auto x = static_cast<float> (0.999 * std::sin (2.0 * pi * 997.0 * i / 48000.0));
        const float e = heritage::quantise (x, 12, HeritageQuantizer::linear) - x;
        sig += static_cast<double> (x) * x;
        err += static_cast<double> (e) * e;
    }
    const double snr = 10.0 * std::log10 (sig / err);
    std::printf ("12-bit linear SNR: %.1f dB\n", snr);
    CHECK_THAT (snr, WithinAbs (74.0, 1.0));
}

TEST_CASE ("companded quantiser: finer when quiet, coarser when loud", "[heritage]")
{
    auto rmsError = [] (float amp, HeritageQuantizer q)
    {
        double err = 0.0;
        for (int i = 0; i < 4800; ++i)
        {
            const auto x = static_cast<float> (amp * std::sin (2.0 * pi * 997.0 * i / 48000.0));
            const float e = heritage::quantise (x, 12, q) - x;
            err += static_cast<double> (e) * e;
        }
        return std::sqrt (err / 4800.0);
    };

    CHECK (rmsError (0.01f, HeritageQuantizer::nonlinear) < 0.5 * rmsError (0.01f, HeritageQuantizer::linear));
    CHECK (rmsError (0.9f, HeritageQuantizer::nonlinear) > rmsError (0.9f, HeritageQuantizer::linear));
    CHECK (heritage::quantise (0.0f, 12, HeritageQuantizer::nonlinear) == 0.0f);
    CHECK (std::abs (heritage::quantise (1.0f, 12, HeritageQuantizer::nonlinear) - 1.0f) < 1e-5f);
}

TEST_CASE ("record stage: rate, length and record pitch", "[heritage]")
{
    const auto src = makeSine (1000.0, 48000.0, 1.0);
    auto dna = heritage::preset (HeritageModel::h1200);
    dna.driveDb = 0.0f;

    const auto p = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
    CHECK (p.asset->sampleRate() == 26040.0);
    CHECK (p.asset->lengthInFrames() == 26040);
    CHECK (p.asset->isComplete());
    CHECK (asDb (*p.asset, 1000.0) > -7.0); // 0.5 amplitude = -6 dB

    // 45 RPM trick: +12 semitones while sampling = half the length, the tone an octave up.
    dna.recordSemitones = 12.0f;
    const auto fast = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
    CHECK (fast.asset->lengthInFrames() == 13020);
    CHECK (asDb (*fast.asset, 2000.0) > -7.0);
    CHECK_THAT (fast.framesPerSourceFrame, WithinAbs (26040.0 / 96000.0, 1e-9));
}

TEST_CASE ("input filter: ideal removes what would alias, none lets it alias", "[heritage]")
{
    // 15 kHz at 48 kHz, sampled at 26.04 kHz (Nyquist 13.02 kHz): alias at 11.04 kHz.
    const auto src = makeSine (15000.0, 48000.0, 1.0);
    auto dna = heritage::preset (HeritageModel::h1200);
    dna.bits = 16;
    dna.driveDb = 0.0f;

    dna.inputFilter = HeritageInputFilter::ideal;
    const auto clean = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
    dna.inputFilter = HeritageInputFilter::none;
    const auto aliased = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
    dna.inputFilter = HeritageInputFilter::butterworth;
    const auto bw = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });

    const double idealAlias = asDb (*clean.asset, 11040.0), noneAlias = asDb (*aliased.asset, 11040.0), bwAlias = asDb (*bw.asset, 11040.0);
    std::printf ("Alias of 15 kHz at 11.04 kHz: ideal %.1f dB, butterworth %.1f dB, none %.1f dB\n", idealAlias, bwAlias, noneAlias);
    CHECK (idealAlias < -60.0);
    CHECK (noneAlias > -8.0);
    CHECK (bwAlias < -20.0);
    CHECK (bwAlias > idealAlias);
}

TEST_CASE ("drive saturates: odd harmonics appear", "[heritage]")
{
    const auto src = makeSine (1000.0, 48000.0, 0.5, 0.8f);
    auto dna = heritage::preset (HeritageModel::h3000);
    dna.driveDb = 0.0f;
    const auto clean = heritage::render (*src, { 0, 24000 }, dna, AssetId { 99 });
    dna.driveDb = 12.0f;
    const auto driven = heritage::render (*src, { 0, 24000 }, dna, AssetId { 99 });
    CHECK (asDb (*clean.asset, 3000.0) < -80.0);
    CHECK (asDb (*driven.asset, 3000.0) > -30.0);
}

TEST_CASE ("DAC without reconstruction filter keeps images, reconstruct does not", "[heritage]")
{
    // 1 kHz printed at 26.04 kHz; the first image sits at 25.04 kHz, which at a 48 kHz host
    // folds to 22.96 kHz. Expected with a zero-order hold and box integration: about -32 dB.
    const auto src = makeSine (1000.0, 48000.0, 1.0);
    auto dna = heritage::preset (HeritageModel::h1200);
    dna.bits = 16;
    dna.driveDb = 0.0f;
    const auto print = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });

    const auto zoh = middle (playPrint (print, dna, 48000.0, 0.0f, 0.9), 48000.0);
    dna.dac = HeritageDac::reconstruct;
    const auto rec = middle (playPrint (print, dna, 48000.0, 0.0f, 0.9), 48000.0);

    const double zohImage = levelDb (zoh, 22960.0, 48000.0), recImage = levelDb (rec, 22960.0, 48000.0);
    std::printf ("Image of 1 kHz (26.04 kHz DAC) at 22.96 kHz: staircase %.1f dB, reconstruct %.1f dB\n", zohImage, recImage);
    CHECK (zohImage > -40.0);
    CHECK (zohImage < -25.0);
    CHECK (recImage < -70.0);
    CHECK (levelDb (zoh, 1000.0, 48000.0) > -7.5); // fundamental nearly unchanged (ZOH droop is small at 1 kHz)
}

TEST_CASE ("drop-sample transposition reads every second frame an octave up", "[heritage]")
{
    const auto src = makeSine (1000.0, 48000.0, 1.0);
    auto dna = heritage::preset (HeritageModel::h1200);
    dna.bits = 16;
    dna.driveDb = 0.0f;
    const auto print = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
    const auto out = playPrint (print, dna, 48000.0, 12.0f, 0.4);
    const auto mid = std::vector<float> (out.begin() + 2400, out.begin() + 2400 + 9600);

    CHECK (levelDb (mid, 2000.0, 48000.0) > -8.0);
    CHECK (levelDb (mid, 1000.0, 48000.0) < -50.0);
}

TEST_CASE ("output filter: 2-pole slope and resonance peak", "[heritage]")
{
    heritage::OutputFilter f;
    f.setup (1000.0f, 0.0f, 48000.0);

    auto gainAt = [&f] (double freq)
    {
        f.s1[0] = f.s2[0] = 0.0f;
        std::vector<float> y (48000);
        for (size_t i = 0; i < y.size(); ++i)
            y[i] = f.process (0, static_cast<float> (std::sin (2.0 * pi * freq * static_cast<double> (i) / 48000.0)));
        return levelDb (y.data() + 24000, 24000, freq, 48000.0);
    };

    CHECK_THAT (gainAt (1000.0), WithinAbs (-3.0, 0.3));     // Butterworth: -3 dB at cutoff
    CHECK_THAT (gainAt (4000.0), WithinAbs (-24.1, 1.0));    // two octaves: about -24 dB
    CHECK_THAT (gainAt (100.0), WithinAbs (0.0, 0.1));

    f.setup (1000.0f, 0.8f, 48000.0);
    CHECK (gainAt (1000.0) > 6.0);                          // resonance: peak at the cutoff
}

TEST_CASE ("print cursor is reported in source frames", "[heritage]")
{
    const auto src = makeSine (1000.0, 48000.0, 1.0);
    auto dna = heritage::preset (HeritageModel::h1200);
    const auto print = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });

    InstrumentSnapshot s;
    s.sources.push_back ({ print.asset->id(), print.asset });
    PlayableCue c;
    c.id = CueId { 1 };
    c.source = print.asset->id();
    c.range = { 0, print.asset->lengthInFrames() };
    c.playback.midiNote = 60;
    c.playback.heritage = dna;
    c.heritagePrint = true;
    c.displaySource = AssetId { 1 };
    c.displayScale = 1.0 / print.framesPerSourceFrame;
    s.cues.push_back (c);
    s.rebuildNoteMap();

    VoiceEngine e;
    e.prepare (48000.0);
    e.noteOn (&s, 1, 60, 1.0f);
    std::vector<float> l (4800), r (4800);
    float* p[2] { l.data(), r.data() };
    e.render (&s, p, 2, 4800);

    bool found = false;
    for (int i = 0; i < VoiceEngine::numSlots; ++i)
        if (const auto cur = e.getCursor (i); cur.position >= 0.0)
        {
            found = true;
            CHECK (cur.source == 1);
            CHECK_THAT (cur.position, WithinAbs (4800.0, 2.0)); // 0.1 s into the source
        }
    CHECK (found);
}

TEST_CASE ("the four models sound measurably different", "[heritage]")
{
    // Three numbers per model, all measured on the played print at a 48 kHz host:
    //  - top end: level of a quiet 10 kHz tone against 500 Hz (the output filter and converter rate decide it)
    //  - grit: level of the 3rd harmonic of a loud 1 kHz tone (input drive and quantiser)
    //  - alias: what a quiet 14 kHz tone leaves at its folded frequency (input filter and rate)
    // This shows the models differ. It does not show that any of them sounds like the original.
    struct Numbers { double top, grit, alias; };
    auto measure = [] (HeritageModel m)
    {
        const auto dna = heritage::preset (m);
        auto play = [&] (double freq, float amp)
        {
            const auto src = makeSine (freq, 48000.0, 1.0, amp);
            const auto print = heritage::render (*src, { 0, 48000 }, dna, AssetId { 99 });
            return middle (playPrint (print, dna, 48000.0, 0.0f, 0.9), 48000.0);
        };
        Numbers n;
        const auto hi = play (10000.0, 0.1f);
        const auto mid = play (500.0, 0.1f);
        n.top = levelDb (hi, 10000.0, 48000.0) - levelDb (mid, 500.0, 48000.0);
        const auto loud = play (1000.0, 0.7f);
        n.grit = levelDb (loud, 3000.0, 48000.0) - levelDb (loud, 1000.0, 48000.0);
        const auto air = play (14000.0, 0.1f);
        const double folded = std::abs (dna.rate - 14000.0);
        n.alias = folded < 23000.0 ? levelDb (air, folded, 48000.0) - levelDb (mid, 500.0, 48000.0) : -120.0;
        std::printf ("%-6s top(10k) %6.1f dB  grit(H3) %6.1f dB  alias %6.1f dB\n",
                     heritage::info (m).name, n.top, n.grit, n.alias);
        return n;
    };

    const auto h60 = measure (HeritageModel::h60);
    const auto h950 = measure (HeritageModel::h950);
    const auto h1200 = measure (HeritageModel::h1200);
    const auto h3000 = measure (HeritageModel::h3000);

    // The character each preset is meant to have.
    CHECK (h950.top < h60.top - 6.0);     // 950: the darkest
    CHECK (h950.top < h3000.top - 6.0);
    CHECK (h1200.alias > h60.alias + 20.0); // 1200: aliases, the others filter
    CHECK (h1200.alias > h3000.alias + 20.0);
    CHECK (h1200.grit > h3000.grit + 10.0); // 1200: the grittiest, 3000 the cleanest
    CHECK (h60.grit > h3000.grit + 6.0);
    CHECK (h3000.top > -3.0);              // 3000: full top end

    // Every pair differs by at least 6 dB in one of the three numbers.
    const Numbers all[] { h60, h950, h1200, h3000 };
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b)
        {
            const double d = std::max ({ std::abs (all[a].top - all[b].top), std::abs (all[a].grit - all[b].grit),
                                         std::abs (all[a].alias - all[b].alias) });
            CHECK (d >= 6.0);
        }
}

TEST_CASE ("DNA is sanitised", "[heritage]")
{
    HeritageDna d;
    d.rate = 1e9;
    d.bits = 99;
    d.outputFilterHz = 50.0f;
    d.driveDb = std::numeric_limits<float>::quiet_NaN();
    d.model = static_cast<HeritageModel> (200);
    d.sanitise();
    CHECK (d.rate == 48000.0);
    CHECK (d.bits == 16);
    CHECK (d.outputFilterHz == 200.0f);
    CHECK (d.driveDb == 0.0f);
    CHECK (d.model == HeritageModel::off);
}
