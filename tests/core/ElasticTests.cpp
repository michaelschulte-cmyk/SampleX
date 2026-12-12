#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/VoiceEngine.h"

#include <chrono>
#include <cmath>
#include <vector>

using namespace samplex::core;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

// Measurements for Elastic (Phase 8). Numbers are measured in the test, on a synthetic signal;
// they say nothing about how a particular recording will sound.

namespace
{
    constexpr double pi = 3.14159265358979323846;

    AudioAssetPtr makeSine (double freq, double rate, double seconds, float amp = 0.5f)
    {
        const auto len = static_cast<SamplePosition> (rate * seconds);
        auto a = std::make_shared<AudioAsset> (AssetId { 1 }, 1, len, rate, std::string {});
        for (SamplePosition i = 0; i < len; ++i)
            a->writePointer (0)[i] = amp * static_cast<float> (std::sin (2.0 * pi * freq * static_cast<double> (i) / rate));
        a->publishFrames (len);
        return a;
    }

    InstrumentSnapshot snapshotFor (AudioAssetPtr asset, CuePlayback pb, SourceRange range)
    {
        InstrumentSnapshot s;
        s.sources.push_back ({ asset->id(), asset });
        PlayableCue c;
        c.id = CueId { 1 };
        c.source = AssetId { 1 };
        c.range = range;
        pb.midiNote = 60;
        c.playback = pb;
        s.cues.push_back (c);
        s.rebuildNoteMap();
        return s;
    }

    /** Renders until the voice ends (or maxSeconds), returns the left channel. */
    std::vector<float> renderAll (VoiceEngine& e, const InstrumentSnapshot& s, double rate, double maxSeconds, int block = 512)
    {
        std::vector<float> out;
        std::vector<float> l (static_cast<size_t> (block)), r (static_cast<size_t> (block));
        const auto maxLen = static_cast<size_t> (maxSeconds * rate);

        while (out.size() < maxLen)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            float* p[2] { l.data(), r.data() };
            e.render (&s, p, 2, block);
            out.insert (out.end(), l.begin(), l.end());

            if (e.numActiveSlots() == 0)
                break;
        }

        return out;
    }

    /** Frequency from interpolated rising zero crossings in [from, to). */
    double frequency (const std::vector<float>& x, size_t from, size_t to, double rate)
    {
        double first = -1.0, last = -1.0;
        int count = 0;

        for (size_t i = from + 1; i < to; ++i)
            if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            {
                const double t = static_cast<double> (i - 1) + static_cast<double> (-x[i - 1]) / static_cast<double> (x[i] - x[i - 1]);
                if (first < 0.0) first = t; else ++count;
                last = t;
            }

        return count > 0 ? count * rate / (last - first) : 0.0;
    }

    /** Index of the last sample above the threshold. */
    size_t lastAudible (const std::vector<float>& x, float threshold = 1e-3f)
    {
        for (size_t i = x.size(); i-- > 0;)
            if (std::abs (x[i]) > threshold)
                return i;
        return 0;
    }

    size_t firstAudible (const std::vector<float>& x, float threshold = 1e-3f)
    {
        for (size_t i = 0; i < x.size(); ++i)
            if (std::abs (x[i]) > threshold)
                return i;
        return x.size();
    }
}

TEST_CASE ("elastic stretch changes length but keeps pitch", "[elastic]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (1000.0, rate, 1.0);

    for (const float stretch : { 0.5f, 1.0f, 1.5f, 2.0f })
    {
        VoiceEngine e;
        e.prepare (rate);
        CuePlayback pb;
        pb.mode = PlayMode::oneShot;
        pb.timeMode = TimeMode::elastic;
        pb.stretch = stretch;
        auto s = snapshotFor (asset, pb, { 0, 48'000 });
        e.noteOn (&s, 1, 60, 1.0f);
        const auto out = renderAll (e, s, rate, 10.0);

        INFO ("stretch " << stretch);
        const double expected = stretch * rate;
        const double end = static_cast<double> (lastAudible (out));
        CHECK (end > expected * 0.97);
        CHECK (end < expected + e.elasticTailSamples() + 0.02 * rate);

        const auto mid = static_cast<size_t> (expected * 0.5);
        CHECK_THAT (frequency (out, mid - 4800, mid + 4800, rate), WithinRel (1000.0, 0.01));
        CHECK (firstAudible (out) < static_cast<size_t> (0.005 * rate)); // zero-latency start
    }
}

TEST_CASE ("elastic pitch shift keeps length", "[elastic]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (1000.0, rate, 1.0);
    VoiceEngine e;
    e.prepare (rate);
    CuePlayback pb;
    pb.mode = PlayMode::oneShot;
    pb.timeMode = TimeMode::elastic;
    pb.pitchSemitones = 12.0f;
    auto s = snapshotFor (asset, pb, { 0, 48'000 });
    e.noteOn (&s, 1, 60, 1.0f);
    const auto out = renderAll (e, s, rate, 5.0);

    CHECK (static_cast<double> (lastAudible (out)) > rate * 0.97);
    CHECK_THAT (frequency (out, 19'200, 28'800, rate), WithinRel (2000.0, 0.01));
}

TEST_CASE ("elastic playback compensates a different source sample rate", "[elastic]")
{
    auto asset = makeSine (1000.0, 44'100.0, 1.0);
    for (const double outRate : { 48'000.0, 96'000.0 })
    {
        VoiceEngine e;
        e.prepare (outRate);
        CuePlayback pb;
        pb.mode = PlayMode::oneShot;
        pb.timeMode = TimeMode::elastic;
        auto s = snapshotFor (asset, pb, { 0, 44'100 });
        e.noteOn (&s, 1, 60, 1.0f);
        const auto out = renderAll (e, s, outRate, 5.0);

        INFO ("output rate " << outRate);
        CHECK (static_cast<double> (lastAudible (out)) > outRate * 0.97);
        CHECK_THAT (frequency (out, static_cast<size_t> (outRate * 0.4), static_cast<size_t> (outRate * 0.6), outRate), WithinRel (1000.0, 0.01));
    }
}

TEST_CASE ("sync mode fits the cue to beats at the host tempo", "[elastic][sync]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (500.0, rate, 1.0);
    VoiceEngine e;
    e.prepare (rate);
    e.setTempo (120.0);
    CuePlayback pb;
    pb.mode = PlayMode::oneShot;
    pb.timeMode = TimeMode::sync;
    pb.syncBeats = 4.0f; // 2 s at 120 BPM
    auto s = snapshotFor (asset, pb, { 0, 48'000 });
    e.noteOn (&s, 1, 60, 1.0f);
    const auto out = renderAll (e, s, rate, 10.0);

    const double end = static_cast<double> (lastAudible (out));
    CHECK (end > 2.0 * rate * 0.97);
    CHECK (end < 2.0 * rate + e.elasticTailSamples() + 0.02 * rate);
    CHECK_THAT (frequency (out, 40'000, 50'000, rate), WithinRel (500.0, 0.01));
}

TEST_CASE ("more elastic voices than stretchers fall back to tape playback", "[elastic]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (440.0, rate, 1.0);
    VoiceEngine e;
    e.prepare (rate);
    CuePlayback pb;
    pb.mode = PlayMode::oneShot;
    pb.timeMode = TimeMode::elastic;
    auto s = snapshotFor (asset, pb, { 0, 48'000 });

    for (int i = 0; i < VoiceEngine::maxElasticVoices + 4; ++i)
        e.noteOn (&s, 1, 60, 1.0f);

    CHECK (e.numSoundingVoices() == VoiceEngine::maxElasticVoices + 4);
    const auto out = renderAll (e, s, rate, 0.2);
    for (const float x : out)
        REQUIRE (std::isfinite (x));
}

TEST_CASE ("elastic voice CPU cost (container measurement, informational)", "[elastic][benchmark]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (440.0, rate, 4.0);
    VoiceEngine e;
    e.prepare (rate);
    CuePlayback pb;
    pb.mode = PlayMode::loopHold;
    pb.timeMode = TimeMode::elastic;
    pb.stretch = 1.3f;
    pb.pitchSemitones = 3.0f;
    auto s = snapshotFor (asset, pb, { 0, 4 * 48'000 });

    for (int i = 0; i < 8; ++i)
        e.noteOn (&s, 1, 60, 1.0f);

    std::vector<float> l (512), r (512);
    float* p[2] { l.data(), r.data() };
    const int blocks = 400; // ~4.3 s of audio
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b)
        e.render (&s, p, 2, 512);
    const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    const double audioSeconds = blocks * 512 / rate;

    // Reported, not asserted against a target: depends on the machine.
    WARN ("8 elastic voices: " << (seconds / audioSeconds * 100.0) << " % of real time on this machine "
          "(" << (seconds / audioSeconds * 100.0 / 8.0) << " % per voice)");
    CHECK (seconds > 0.0);
}

TEST_CASE ("global pitch: tape cues change speed, elastic cues keep their length", "[elastic][global]")
{
    constexpr double rate = 48'000.0;
    auto asset = makeSine (1000.0, rate, 1.0);

    // Tape: +12 st globally = an octave up and half as long.
    {
        VoiceEngine e;
        e.prepare (rate);
        e.setGlobalPitch (12.0);
        CuePlayback pb;
        pb.mode = PlayMode::oneShot;
        auto s = snapshotFor (asset, pb, { 0, 48'000 });
        e.noteOn (&s, 1, 60, 1.0f);
        const auto out = renderAll (e, s, rate, 3.0);
        CHECK_THAT (frequency (out, 2400, 12000, rate), WithinRel (2000.0, 0.01));
        CHECK_THAT (static_cast<double> (lastAudible (out)), WithinAbs (24'000.0, 300.0));
    }

    // Changing it while a voice sounds takes effect at once (block rate).
    {
        VoiceEngine e;
        e.prepare (rate);
        CuePlayback pb;
        pb.mode = PlayMode::oneShot;
        auto s = snapshotFor (asset, pb, { 0, 48'000 });
        e.noteOn (&s, 1, 60, 1.0f);
        std::vector<float> l (4800), r (4800);
        float* p[2] { l.data(), r.data() };
        e.render (&s, p, 2, 4800);
        e.setGlobalPitch (-12.0);
        std::fill (l.begin(), l.end(), 0.0f);
        e.render (&s, p, 2, 4800);
        CHECK_THAT (frequency (l, 0, 4800, rate), WithinRel (500.0, 0.01));
    }

    // Elastic: +7 st globally changes pitch, not length.
    {
        VoiceEngine e;
        e.prepare (rate);
        e.setGlobalPitch (7.0);
        CuePlayback pb;
        pb.mode = PlayMode::oneShot;
        pb.timeMode = TimeMode::elastic;
        auto s = snapshotFor (asset, pb, { 0, 48'000 });
        e.noteOn (&s, 1, 60, 1.0f);
        const auto out = renderAll (e, s, rate, 3.0);
        CHECK_THAT (frequency (out, 9600, 38400, rate), WithinRel (1000.0 * std::pow (2.0, 7.0 / 12.0), 0.01));
        CHECK_THAT (static_cast<double> (lastAudible (out)), WithinAbs (48'000.0, 2400.0));
    }
}
