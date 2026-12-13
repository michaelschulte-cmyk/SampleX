#include <algorithm>
#include <cmath>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/Analysis.h"
#include "samplex/core/Flip.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace samplex::core;

// Analysis and Flip (Phase 12, first stage). The drum and melodic signals are synthetic
// stand-ins (sine kick with pitch drop, noise snare, high-passed noise hat, sine chords).
// They show that the rules work as designed; real recordings are harder and are not
// measured here.

namespace
{
    constexpr double pi = 3.14159265358979323846;

    struct Noise
    {
        std::uint32_t s = 7;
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

    void addKick (std::vector<float>& x, SamplePosition at, double rate, float g = 0.9f)
    {
        double phase = 0.0;
        for (SamplePosition i = 0; i < static_cast<SamplePosition> (rate * 0.35) && at + i < static_cast<SamplePosition> (x.size()); ++i)
        {
            const double t = static_cast<double> (i) / rate;
            const double f = 50.0 + 90.0 * std::exp (-t / 0.03);
            phase += 2.0 * pi * f / rate;
            const double fade = std::min (1.0, (0.35 - t) / 0.05); // no click at the end of the hit
            x[static_cast<size_t> (at + i)] += g * static_cast<float> (fade * std::exp (-t / 0.12) * std::sin (phase));
        }
    }

    void addSnare (std::vector<float>& x, SamplePosition at, double rate, Noise& n, float g = 0.7f)
    {
        float lp = 0.0f;
        for (SamplePosition i = 0; i < static_cast<SamplePosition> (rate * 0.25) && at + i < static_cast<SamplePosition> (x.size()); ++i)
        {
            const double t = static_cast<double> (i) / rate;
            const float w = n.next();
            lp += 0.35f * (w - lp); // one-pole low-pass near 3 kHz: snare noise is darker than a hat
            const auto body = static_cast<float> (0.25 * std::sin (2.0 * pi * 190.0 * t) * std::exp (-t / 0.04));
            const auto fade = static_cast<float> (std::min (1.0, (0.25 - t) / 0.05));
            x[static_cast<size_t> (at + i)] += fade * g * (static_cast<float> (std::exp (-t / 0.07)) * (0.15f * w + 1.6f * lp) + body);
        }
    }

    void addHat (std::vector<float>& x, SamplePosition at, double rate, Noise& n, float g = 0.4f)
    {
        float prev = 0.0f, prev2 = 0.0f;
        for (SamplePosition i = 0; i < static_cast<SamplePosition> (rate * 0.08) && at + i < static_cast<SamplePosition> (x.size()); ++i)
        {
            const double t = static_cast<double> (i) / rate;
            const float w = n.next();
            const float hp = w - 2.0f * prev + prev2; // second difference: strong high-pass
            prev2 = prev;
            prev = w;
            x[static_cast<size_t> (at + i)] += g * 0.5f * hp * static_cast<float> (std::exp (-t / 0.015));
        }
    }

    /** Two bars at the given tempo: kick 1 and 3 (+ the "and" of 3), snare 2 and 4, hats on eighths. */
    std::vector<float> drumLoop (double bpm, double rate, int bars = 2)
    {
        const double beat = 60.0 / bpm * rate;
        const auto len = static_cast<size_t> (std::lround (beat * 4.0 * bars));
        std::vector<float> x (len);
        Noise n;
        for (auto& v : x)
            v = 0.0005f * n.next();
        for (int b = 0; b < bars * 4; ++b)
        {
            const auto at = static_cast<SamplePosition> (std::lround (beat * b));
            if (b % 2 == 0)
                addKick (x, at, rate);
            else
                addSnare (x, at, rate, n);
            if (b % 4 == 2)
                addKick (x, at + static_cast<SamplePosition> (beat * 0.5), rate, 0.7f);
            else
                addHat (x, at + static_cast<SamplePosition> (beat * 0.5), rate, n);
        }
        return x;
    }

    /** Sustained chords (A minor - F - C - G... kept in A minor) with soft attacks. */
    std::vector<float> chords (double rate, double seconds = 8.0)
    {
        const int progression[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 52, 55, 59 } }; // Am F C Em
        const auto len = static_cast<size_t> (rate * seconds);
        std::vector<float> x (len);
        const double chordLen = seconds / 4.0;
        for (size_t i = 0; i < len; ++i)
        {
            const double t = static_cast<double> (i) / rate;
            const auto c = std::min<size_t> (3, static_cast<size_t> (t / chordLen));
            const double local = t - static_cast<double> (c) * chordLen;
            const double env = std::min (1.0, local / 0.08) * std::min (1.0, (chordLen - local) / 0.08);
            double s = 0.0;
            for (const int note : progression[c])
            {
                const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                s += std::sin (2.0 * pi * f * t) + 0.3 * std::sin (4.0 * pi * f * t);
            }
            // A bass note on A every chord keeps the tonic strong.
            s += 0.8 * std::sin (2.0 * pi * 110.0 * t);
            x[i] = static_cast<float> (0.15 * env * s);
        }
        return x;
    }
}

TEST_CASE ("single hits are classified as kick, snare and hat", "[analysis]")
{
    const double rate = 48000.0;
    Noise n;
    std::vector<float> x (static_cast<size_t> (rate * 1.5));
    addKick (x, 1000, rate);
    addSnare (x, 25000, rate, n);
    addHat (x, 50000, rate, n);
    const auto a = makeAsset (x, rate);

    const auto k = classifyHit (*a, 1000, 25000);
    const auto s = classifyHit (*a, 25000, 50000);
    const auto h = classifyHit (*a, 50000, static_cast<SamplePosition> (x.size()));

    std::printf ("kick:  centroid %.0f Hz low %.2f high %.2f flat %.3f decay %.0f ms\n", k.centroidHz, k.lowRatio, k.highRatio, k.flatness, k.decayMs);
    std::printf ("snare: centroid %.0f Hz low %.2f high %.2f flat %.3f decay %.0f ms\n", s.centroidHz, s.lowRatio, s.highRatio, s.flatness, s.decayMs);
    std::printf ("hat:   centroid %.0f Hz low %.2f high %.2f flat %.3f decay %.0f ms\n", h.centroidHz, h.lowRatio, h.highRatio, h.flatness, h.decayMs);

    CHECK (k.cls == HitClass::kick);
    CHECK (s.cls == HitClass::snare);
    CHECK (h.cls == HitClass::hat);
}

TEST_CASE ("a drum loop is recognised with its tempo and its hits", "[analysis]")
{
    for (const double bpm : { 84.0, 96.0, 128.0, 160.0 })
    {
        const double rate = 44100.0;
        const auto x = drumLoop (bpm, rate);
        const auto a = makeAsset (x, rate);
        const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

        std::printf ("%.0f BPM loop: found %.2f BPM (conf %.2f), %zu hits: %d kick %d snare %d hat %d perc %d tone, drum %.2f\n",
                     bpm, an.bpm, an.tempoConfidence, an.hits.size(), an.count (HitClass::kick), an.count (HitClass::snare),
                     an.count (HitClass::hat), an.count (HitClass::perc), an.count (HitClass::tonal), an.drumConfidence);

        CHECK (an.drumLoop);
        CHECK (an.tempoConfidence > 0.25f);
        // 160 BPM may come out as 80 (half time): tempo has an octave ambiguity that rules
        // cannot settle; the UI offers x2 and /2. The other tempos must be exact.
        const double found = bpm > 150.0 && an.bpm < 0.75 * bpm ? an.bpm * 2.0 : an.bpm;
        CHECK (std::abs (found - bpm) / bpm < 0.01);
        CHECK (an.count (HitClass::kick) == 6);   // 4 on the beat + 2 on the "and" of 3
        CHECK (an.count (HitClass::snare) == 4);
        CHECK (an.count (HitClass::hat) == 6);
    }
}

TEST_CASE ("sustained chords are melodic, with the right key", "[analysis]")
{
    const double rate = 48000.0;
    const auto x = chords (rate);
    const auto a = makeAsset (x, rate);
    const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

    std::printf ("chords: %zu hits, drum %.2f, key %s (conf %.2f), bpm %.1f (conf %.2f)\n", an.hits.size(), an.drumConfidence,
                 keyName (an.keyRoot, an.minor), an.keyConfidence, an.bpm, an.tempoConfidence);

    CHECK_FALSE (an.drumLoop);
    CHECK (an.bpm == 0.0); // no steady pulse in sustained chords: no grid
    CHECK (an.keyRoot == 9);
    CHECK (an.minor);
}

TEST_CASE ("Flip builds a drum kit with kicks, snares and choked hats in rows", "[flip]")
{
    const double rate = 44100.0;
    const auto x = drumLoop (96.0, rate);
    const auto a = makeAsset (x, rate);
    const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

    FlipSettings s;
    s.algorithm = FlipAlgorithm::drumKit;
    s.density = 1.0f;
    s.variation = 0.0f;
    const auto flip = generateFlip (*a, an, s);
    std::printf ("%s\n", flip.summary.c_str());

    REQUIRE (flip.used == FlipAlgorithm::drumKit);
    int kicks = 0, snares = 0, hats = 0;
    for (const auto& c : flip.cues)
    {
        REQUIRE (c.pad >= 0);
        REQUIRE (c.pad < 16);
        const auto h = std::find_if (an.hits.begin(), an.hits.end(), [&] (const Hit& hit) { return hit.position == c.range.start; });
        REQUIRE (h != an.hits.end());
        if (c.pad < 4) { CHECK (h->cls == HitClass::kick); ++kicks; }
        else if (c.pad < 8) { CHECK (h->cls == HitClass::snare); ++snares; }
        else if (c.pad < 12) { CHECK (h->cls == HitClass::hat); CHECK (c.playback.chokeGroup == 1); ++hats; }
        CHECK (c.playback.mode == PlayMode::gate); // Michael: every cue plays only while held
        CHECK (c.range.end > c.range.start);
    }
    CHECK (kicks >= 2);
    CHECK (snares >= 2);
    CHECK (hats >= 2);
}

TEST_CASE ("Flip is reproducible per seed and covers the sample", "[flip]")
{
    const double rate = 48000.0;
    const auto x = chords (rate);
    const auto a = makeAsset (x, rate);
    const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

    for (const auto algo : { FlipAlgorithm::melodicChop, FlipAlgorithm::reorder })
    {
        FlipSettings s;
        s.algorithm = algo;
        s.density = 0.5f;   // 10 pads
        s.variation = 0.7f;
        s.seed = 42;

        const auto f1 = generateFlip (*a, an, s);
        const auto f2 = generateFlip (*a, an, s);
        s.seed = 43;
        const auto f3 = generateFlip (*a, an, s);
        std::printf ("%s\n", f1.summary.c_str());

        REQUIRE (f1.cues.size() == f2.cues.size());
        CHECK (f1.cues.size() >= 6);
        CHECK (f1.cues.size() <= 10);
        bool same = true, differs = f1.cues.size() != f3.cues.size();
        SamplePosition first = an.range.end, last = 0;
        for (size_t i = 0; i < f1.cues.size(); ++i)
        {
            same = same && f1.cues[i].range == f2.cues[i].range && f1.cues[i].playback == f2.cues[i].playback;
            if (! differs && (f1.cues[i].range != f3.cues[i].range || f1.cues[i].playback != f3.cues[i].playback))
                differs = true;
            first = std::min (first, f1.cues[i].range.start);
            last = std::max (last, f1.cues[i].range.end);
            CHECK (f1.cues[i].range.start >= 0);
            CHECK (f1.cues[i].range.end <= an.range.end);
        }
        CHECK (same);
        CHECK (differs);
        // The whole sample is used, not only its beginning.
        CHECK (last - first > an.range.length() / 2);
    }
}

TEST_CASE ("FlipRandom gives the same sequence everywhere", "[flip]")
{
    FlipRandom r (1);
    CHECK (r.next() == 270369u);
    CHECK (r.next() == 67634689u);
}

TEST_CASE ("every Flip style makes gated cues inside the sample, and styles differ", "[flip]")
{
    const double rate = 44100.0;
    for (const bool drums : { true, false })
    {
        const auto x = drums ? drumLoop (96.0, rate) : chords (rate);
        const auto a = makeAsset (x, rate);
        const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

        std::vector<std::vector<SourceRange>> layouts;
        for (int algo = 1; algo < numFlipAlgorithms; ++algo)
            for (const float variation : { 0.0f, 1.0f })
            {
                FlipSettings s;
                s.algorithm = static_cast<FlipAlgorithm> (algo);
                s.density = 1.0f;
                s.variation = variation;
                s.seed = 7;
                const auto f = generateFlip (*a, an, s);
                INFO (flipAlgorithmName (s.algorithm) << ": " << f.summary);
                CHECK (f.cues.size() >= 4);
                std::vector<int> padsUsed;
                std::vector<SourceRange> ranges;
                for (const auto& c : f.cues)
                {
                    CHECK (c.playback.mode == PlayMode::gate);
                    CHECK (c.range.start >= 0);
                    CHECK (c.range.end <= an.range.end);
                    CHECK (c.range.length() >= 64);
                    CHECK (c.pad >= 0);
                    CHECK (c.pad < 16);
                    CHECK (std::find (padsUsed.begin(), padsUsed.end(), c.pad) == padsUsed.end());
                    padsUsed.push_back (c.pad);
                    ranges.push_back (c.range);
                }
                if (variation == 0.0f)
                    layouts.push_back (ranges);
            }

        // Styles are not all the same layout.
        int distinct = 0;
        for (size_t i = 0; i < layouts.size(); ++i)
            if (std::none_of (layouts.begin(), layouts.begin() + static_cast<long> (i), [&] (auto& l) { return l == layouts[i]; }))
                ++distinct;
        CHECK (distinct >= 6);
    }
}

TEST_CASE ("key chops play the phrase on the minor scale", "[flip]")
{
    const double rate = 48000.0;
    const auto x = chords (rate);
    const auto a = makeAsset (x, rate);
    const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });
    FlipSettings s;
    s.algorithm = FlipAlgorithm::keyChops;
    s.density = 1.0f;
    s.variation = 0.0f;
    const auto f = generateFlip (*a, an, s);
    REQUIRE (f.cues.size() == 16);
    const float expected[] = { -12, -10, -9, -7, -5, -4, -2, 0, 2, 3, 5, 7, 8, 10, 12, 14 };
    for (const auto& c : f.cues)
        CHECK (c.playback.pitchSemitones == expected[c.pad]);
}

TEST_CASE ("Flip Studio concepts: every vibe gives distinct, valid concepts; lock and preserve key", "[flip]")
{
    const double rate = 44100.0;
    for (const bool drums : { true, false })
    {
        const auto x = drums ? drumLoop (96.0, rate) : chords (rate);
        const auto a = makeAsset (x, rate);
        const auto an = analyseSample (*a, { 0, static_cast<SamplePosition> (x.size()) });

        for (int v = 0; v < numFlipVibes; ++v)
        {
            FlipSettings s;
            s.vibe = static_cast<FlipVibe> (v);
            s.density = 1.0f;
            s.variation = 0.5f;
            s.seed = 11;
            const auto concepts = generateConcepts (*a, an, s, 4);
            REQUIRE (concepts.size() == 4);

            std::vector<FlipAlgorithm> used;
            for (const auto& f : concepts)
            {
                INFO (flipVibeInfo (s.vibe).name << " / " << f.title << ": " << f.summary);
                CHECK (f.cues.size() >= 2);
                CHECK (f.vibe == s.vibe);
                CHECK (! f.title.empty());
                for (const auto& c : f.cues)
                {
                    CHECK (c.playback.mode == PlayMode::gate);
                    CHECK (c.range.end <= an.range.end);
                    CHECK (c.pad < 16);
                }
                if (std::find (used.begin(), used.end(), f.used) == used.end())
                    used.push_back (f.used);
            }
            INFO (flipVibeInfo (s.vibe).name);
            CHECK (used.size() >= 3); // concepts are different techniques, not re-rolls

            // Same seed, same concepts.
            const auto again = generateConcepts (*a, an, s, 4);
            for (size_t k = 0; k < 4; ++k)
            {
                REQUIRE (again[k].cues.size() == concepts[k].cues.size());
                for (size_t i = 0; i < again[k].cues.size(); ++i)
                    CHECK (again[k].cues[i].range == concepts[k].cues[i].range);
            }

            // Lock: a kept concept comes back unchanged, the others change.
            s.seed = 12345;
            const auto rerolled = generateConcepts (*a, an, s, 4, { nullptr, &concepts[1], nullptr, nullptr });
            REQUIRE (rerolled[1].cues.size() == concepts[1].cues.size());
            for (size_t i = 0; i < rerolled[1].cues.size(); ++i)
                CHECK (rerolled[1].cues[i].range == concepts[1].cues[i].range);
            CHECK (rerolled[1].title == concepts[1].title);
        }

        // Preserve key: only octave shifts outside Key chops.
        FlipSettings s;
        s.variation = 1.0f;
        s.density = 1.0f;
        s.preserveKey = true;
        for (int algo = 1; algo < numFlipAlgorithms; ++algo)
        {
            s.algorithm = static_cast<FlipAlgorithm> (algo);
            if (s.algorithm == FlipAlgorithm::keyChops)
                continue;
            for (std::uint32_t seed = 1; seed < 6; ++seed)
            {
                s.seed = seed;
                for (const auto& c : generateFlip (*a, an, s).cues)
                {
                    INFO (flipAlgorithmName (s.algorithm) << " pitch " << c.playback.pitchSemitones);
                    CHECK (std::fmod (std::abs (c.playback.pitchSemitones), 12.0f) == 0.0f);
                }
            }
        }
    }
}
