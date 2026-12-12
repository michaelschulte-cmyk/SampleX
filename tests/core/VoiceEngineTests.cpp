#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/VoiceEngine.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <vector>

using namespace samplex::core;
using Catch::Matchers::WithinAbs;

namespace
{
    constexpr double rate = 48'000.0;

    struct Out
    {
        explicit Out (int n) : l (static_cast<size_t> (n), 0.0f), r (static_cast<size_t> (n), 0.0f) {}
        std::vector<float> l, r;
        float* ptrs[2] { l.data(), r.data() };
        void clear() { std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f); }
    };

    template <typename Fn>
    AudioAssetPtr makeAsset (SamplePosition len, double sr, Fn&& fn, SamplePosition publish = -1)
    {
        auto a = std::make_shared<AudioAsset> (AssetId { 1 }, 1, len, sr, std::string {});
        for (SamplePosition i = 0; i < len; ++i)
            a->writePointer (0)[i] = fn (i);
        a->publishFrames (publish < 0 ? len : publish);
        return a;
    }

    AudioAssetPtr makeDc (SamplePosition len = 48'000) { return makeAsset (len, rate, [] (SamplePosition) { return 1.0f; }); }

    InstrumentSnapshot makeSnapshot (AudioAssetPtr asset, std::vector<PlayableCue> cues)
    {
        InstrumentSnapshot s;
        s.sources.push_back ({ asset->id(), asset });
        s.cues = std::move (cues);
        s.rebuildNoteMap();
        return s;
    }

    PlayableCue cue (std::uint64_t id, SamplePosition start, SamplePosition end, int note, PlayMode mode = PlayMode::gate)
    {
        PlayableCue c;
        c.id = CueId { id };
        c.source = AssetId { 1 };
        c.range = { start, end };
        c.playback.mode = mode;
        c.playback.midiNote = note;
        return c;
    }

    void render (VoiceEngine& e, const InstrumentSnapshot& s, Out& o, int n)
    {
        o.clear();
        e.render (&s, o.ptrs, 2, n);
    }
}

TEST_CASE ("gate: attack, sustain while held, release after note-off", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (makeDc(), { cue (1, 0, 48'000, 60) });
    Out o (4800);

    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 4800);

    CHECK (o.l[0] > 0.0f);                      // starts on the very first sample
    CHECK (o.l[0] < 0.1f);                      // but with an attack, not a jump
    CHECK_THAT (o.l[100], WithinAbs (1.0, 1e-4)); // unity gain for a centred mono source
    CHECK_THAT (o.r[4000], WithinAbs (1.0, 1e-4));

    e.noteOff (1, 60);
    render (e, s, o, 4800);
    CHECK (o.l[0] > 0.9f);
    CHECK (o.l[719] < 0.01f);                   // 15 ms release
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("one-shot ignores note-off and ends at the cue end with an edge fade", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (makeDc(), { cue (1, 1000, 2000, 36, PlayMode::oneShot) });
    Out o (2000);

    e.noteOn (&s, 1, 36, 1.0f);
    e.noteOff (1, 36);
    render (e, s, o, 2000);

    CHECK_THAT (o.l[500], WithinAbs (1.0, 1e-4));
    CHECK (o.l[999] < 0.05f);                    // faded into the end
    CHECK_THAT (o.l[1000], WithinAbs (0.0, 1e-9)); // exactly 1000 frames, then silence
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("playback reads the cue range sample-accurately, forward and reverse", "[voice]")
{
    auto asset = makeAsset (10'000, rate, [] (SamplePosition i) { return static_cast<float> (i) / 10'000.0f; });
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 2000, 3000, 60, PlayMode::oneShot);
    c.playback.attackMs = 0.5f;
    c.playback.edgeFadeMs = 0.0f;
    auto s = makeSnapshot (asset, { c });
    Out o (1200);

    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 1200);
    CHECK_THAT (o.l[100], WithinAbs (2100.0 / 10'000.0, 1e-5));
    CHECK_THAT (o.l[999], WithinAbs (2999.0 / 10'000.0, 1e-5));
    CHECK_THAT (o.l[1000], WithinAbs (0.0, 1e-9));

    s.cues[0].playback.reverse = true;
    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 1200);
    CHECK_THAT (o.l[100], WithinAbs (2899.0 / 10'000.0, 1e-5));
    CHECK_THAT (o.l[999], WithinAbs (2000.0 / 10'000.0, 1e-5));
    CHECK_THAT (o.l[1000], WithinAbs (0.0, 1e-9));
}

TEST_CASE ("loop hold keeps playing past the cue end while held", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 4800, 5280, 60, PlayMode::loopHold);
    c.playback.loopCrossfadeMs = 2.0f;
    auto s = makeSnapshot (makeDc (10'000), { c });
    Out o (4800);

    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 4800);
    CHECK_THAT (o.l[4799], WithinAbs (1.0, 1e-3)); // 10 loop cycles later still at full level

    const auto cursor = e.getCursor (0);
    CHECK (cursor.position >= 4800.0);
    CHECK (cursor.position <= 5280.0);

    e.noteOff (1, 60);
    render (e, s, o, 4800);
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("ping-pong loop stays inside the loop region", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 1000, 2000, 60, PlayMode::loopToggle);
    c.playback.loopDirection = LoopDirection::pingPong;
    auto s = makeSnapshot (makeDc (4000), { c });
    Out o (2000);

    e.noteOn (&s, 1, 60, 1.0f);

    for (int block = 0; block < 200; ++block)
    {
        render (e, s, o, 64);
        const auto p = e.getCursor (0).position;
        REQUIRE (p >= 1000.0 - 1.0);
        REQUIRE (p <= 2000.0);
    }

    e.noteOn (&s, 1, 60, 1.0f); // toggle: second press stops
    render (e, s, o, 2000);
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("loop crossfade removes the jump at an unmatched loop seam", "[voice]")
{
    // Ramp source: without a crossfade the loop seam would jump by the full loop height.
    auto asset = makeAsset (20'000, rate, [] (SamplePosition i) { return static_cast<float> (i) / 20'000.0f; });
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 10'000, 12'000, 60, PlayMode::loopHold);
    c.playback.loopCrossfadeMs = 10.0f;
    auto s = makeSnapshot (asset, { c });
    Out o (8000);

    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 8000);

    float maxJump = 0.0f;
    for (size_t i = 200; i < o.l.size(); ++i)
        maxJump = std::max (maxJump, std::abs (o.l[i] - o.l[i - 1]));

    CHECK (maxJump < 0.01f); // the uncrossfaded seam would be 0.1
}

TEST_CASE ("choke groups and mono fade the previous voice quickly", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto open = cue (1, 0, 40'000, 42, PlayMode::oneShot);
    auto closed = cue (2, 0, 40'000, 44, PlayMode::oneShot);
    open.playback.chokeGroup = closed.playback.chokeGroup = 1;
    auto s = makeSnapshot (makeDc(), { open, closed });
    Out o (480);

    e.noteOn (&s, 1, 42, 1.0f);
    render (e, s, o, 100);
    e.noteOn (&s, 1, 44, 1.0f);
    render (e, s, o, 480);
    CHECK (e.numActiveSlots() == 1);   // the open hat is gone after 3 ms
    CHECK (e.numSoundingVoices() == 1);

    // Without mono, retriggering layers; with mono it replaces.
    e.panic();
    render (e, s, o, 480);
    e.noteOn (&s, 1, 42, 1.0f);
    e.noteOn (&s, 1, 42, 1.0f);
    CHECK (e.numSoundingVoices() == 1); // choke group 1 also chokes itself

    s.cues[0].playback.chokeGroup = 0;
    s.cues[0].playback.mono = false;
    e.panic();
    render (e, s, o, 480);
    e.noteOn (&s, 1, 42, 1.0f);
    e.noteOn (&s, 1, 42, 1.0f);
    CHECK (e.numSoundingVoices() == 2);

    s.cues[0].playback.mono = true;
    e.noteOn (&s, 1, 42, 1.0f);
    CHECK (e.numSoundingVoices() == 1);
}

TEST_CASE ("sustain pedal holds gate voices until released", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (makeDc(), { cue (1, 0, 48'000, 60) });
    Out o (1000);

    e.sustainPedal (1, true);
    e.noteOn (&s, 1, 60, 1.0f);
    e.noteOff (1, 60);
    render (e, s, o, 1000);
    CHECK_THAT (o.l[999], WithinAbs (1.0, 1e-4));

    e.sustainPedal (1, false);
    render (e, s, o, 1000);
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("polyphony is limited to 128 sounding voices with click-free stealing", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    std::vector<PlayableCue> cues;
    for (int n = 0; n < 128; ++n)
        cues.push_back (cue (static_cast<std::uint64_t> (n + 1), 0, 48'000, n, PlayMode::oneShot));
    auto s = makeSnapshot (makeDc(), cues);
    Out o (256);

    for (int i = 0; i < 300; ++i)
        e.noteOn (&s, 1, i % 128, 1.0f);

    CHECK (e.numSoundingVoices() <= VoiceEngine::maxPolyphony);
    CHECK (e.numActiveSlots() <= VoiceEngine::numSlots);
    render (e, s, o, 256);
    CHECK (std::isfinite (o.l[255]));
}

TEST_CASE ("pitch and sample-rate conversion set the playback speed", "[voice]")
{
    SECTION ("+12 semitones doubles the speed")
    {
        VoiceEngine e;
        e.prepare (rate);
        auto c = cue (1, 0, 40'000, 60);
        c.playback.pitchSemitones = 12.0f;
        auto s = makeSnapshot (makeDc(), { c });
        Out o (1000);
        e.noteOn (&s, 1, 60, 1.0f);
        render (e, s, o, 1000);
        CHECK_THAT (e.getCursor (0).position, WithinAbs (2000.0, 1e-6));
    }

    for (const double outRate : { 44'100.0, 88'200.0, 96'000.0, 192'000.0 })
    {
        VoiceEngine e;
        e.prepare (outRate);
        auto s = makeSnapshot (makeDc(), { cue (1, 0, 48'000, 60) });
        Out o (1000);
        e.noteOn (&s, 1, 60, 1.0f);
        render (e, s, o, 1000);
        CHECK_THAT (e.getCursor (0).position, WithinAbs (1000.0 * rate / outRate, 1e-6));
        CHECK_THAT (o.l[999], WithinAbs (1.0, 1e-3));
    }
}

TEST_CASE ("unmapped notes play the fallback, mapped channel filters apply", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 0, 1000, 60);
    c.playback.midiChannel = 2;
    auto s = makeSnapshot (makeDc(), { c });
    s.hasFallback = true;
    s.fallback = cue (99, 0, 48'000, -1);
    Out o (480);

    e.noteOn (&s, 1, 72, 1.0f); // unmapped → fallback
    render (e, s, o, 10);
    CHECK (e.getCursor (0).position > 0.0);

    e.panic();
    render (e, s, o, 480);
    s.hasFallback = false;
    e.noteOn (&s, 1, 60, 1.0f); // wrong channel, nothing mapped there
    CHECK (e.numActiveSlots() == 0);
    e.noteOn (&s, 2, 60, 1.0f);
    CHECK (e.numActiveSlots() == 1);
}

TEST_CASE ("velocity, gain and pan", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto c = cue (1, 0, 48'000, 60);
    c.playback.gainDb = -6.0f;
    c.playback.pan = 1.0f;
    auto s = makeSnapshot (makeDc(), { c });
    Out o (200);

    e.noteOn (&s, 1, 60, 0.5f);
    render (e, s, o, 200);
    CHECK_THAT (o.l[150], WithinAbs (0.0, 1e-6));
    CHECK_THAT (o.r[150], WithinAbs (0.5 * std::pow (10.0, -6.0 / 20.0) * std::sqrt (2.0), 1e-4));

    e.panic();
    render (e, s, o, 200);
    s.cues[0].playback.velocitySensitivity = 0.0f;
    s.cues[0].playback.pan = 0.0f;
    s.cues[0].playback.gainDb = 0.0f;
    e.noteOn (&s, 1, 60, 0.1f);
    render (e, s, o, 200);
    CHECK_THAT (o.l[150], WithinAbs (1.0, 1e-4));
}

TEST_CASE ("output does not depend on the block size", "[voice]")
{
    auto asset = makeAsset (48'000, rate, [] (SamplePosition i) { return static_cast<float> (std::sin (0.05 * static_cast<double> (i))); });
    auto c = cue (1, 100, 20'000, 60, PlayMode::loopHold);
    c.playback.pitchSemitones = 3.3f;
    c.playback.loopStart = 5000;
    c.playback.loopEnd = 9000;
    auto s = makeSnapshot (asset, { c });

    constexpr int total = 30'000;
    VoiceEngine a, b;
    a.prepare (rate);
    b.prepare (rate);
    a.noteOn (&s, 1, 60, 0.8f);
    b.noteOn (&s, 1, 60, 0.8f);

    Out whole (total);
    a.render (&s, whole.ptrs, 2, total);

    Out parts (total);
    std::mt19937 rng (7);
    for (int pos = 0; pos < total;)
    {
        const int n = std::min (total - pos, static_cast<int> (rng() % 700) + 1);
        float* p[2] { parts.l.data() + pos, parts.r.data() + pos };
        b.render (&s, p, 2, n);
        pos += n;
    }

    for (size_t i = 0; i < static_cast<size_t> (total); ++i)
        REQUIRE (whole.l[i] == parts.l[i]);
}

TEST_CASE ("voices wait for audio that is still being decoded", "[voice]")
{
    auto asset = makeAsset (10'000, rate, [] (SamplePosition) { return 1.0f; }, 100);
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (asset, { cue (1, 0, 10'000, 60, PlayMode::oneShot) });
    Out o (500);

    e.noteOn (&s, 1, 60, 1.0f);
    render (e, s, o, 500);
    CHECK (e.getCursor (0).position < 100.0); // held, not played past the decoded part
    CHECK (e.numActiveSlots() == 1);

    asset->publishFrames (10'000);
    render (e, s, o, 500);
    CHECK (e.getCursor (0).position > 300.0);
}

TEST_CASE ("removing a source from the snapshot ends its voices", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (makeDc(), { cue (1, 0, 48'000, 60) });
    Out o (100);
    e.noteOn (&s, 1, 60, 1.0f);

    InstrumentSnapshot empty;
    o.clear();
    e.render (&empty, o.ptrs, 2, 100);
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("chromatic and hybrid key modes transpose one cue around its root", "[voice][keys]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto slice = cue (1, 0, 40'000, 36);
    auto melodic = cue (2, 0, 40'000, 60);
    auto s = makeSnapshot (makeDc(), { slice, melodic });
    s.hasChromatic = true;
    s.chromatic = melodic;
    Out o (1000);

    s.keyMode = KeyMode::chromatic;
    e.noteOn (&s, 1, 72, 1.0f); // an octave above the root
    render (e, s, o, 1000);
    CHECK_THAT (e.positionOf (1, 72), WithinAbs (2000.0, 1e-6));
    e.noteOn (&s, 1, 36, 1.0f); // even mapped notes play the chromatic cue
    render (e, s, o, 1000);
    CHECK_THAT (e.positionOf (1, 36), WithinAbs (250.0, 1e-6)); // two octaves down

    e.panic();
    render (e, s, o, 1000);
    s.keyMode = KeyMode::hybrid;
    e.noteOn (&s, 1, 36, 1.0f); // mapped: the slice at original pitch
    e.noteOn (&s, 1, 48, 1.0f); // unmapped: chromatic, one octave down
    render (e, s, o, 1000);
    CHECK_THAT (e.positionOf (1, 36), WithinAbs (1000.0, 1e-6));
    CHECK_THAT (e.positionOf (1, 48), WithinAbs (500.0, 1e-6));

    e.panic();
    render (e, s, o, 1000);
    s.keyMode = KeyMode::slice;
    e.noteOn (&s, 1, 48, 1.0f); // unmapped, no fallback: silent
    CHECK (e.numActiveSlots() == 0);
}

TEST_CASE ("internal triggers play a cue without the note map and report their position", "[voice]")
{
    VoiceEngine e;
    e.prepare (rate);
    auto s = makeSnapshot (makeDc(), {});
    auto whole = cue (99, 0, 48'000, -1);
    Out o (480);

    e.trigger (&s, whole, 0, -2, 1.0f);
    render (e, s, o, 480);
    CHECK_THAT (e.positionOf (0, -2), WithinAbs (480.0, 1e-6));
    CHECK (e.positionOf (1, -2) < 0.0);

    e.noteOff (0, -2);
    render (e, s, o, 480);
    render (e, s, o, 480);
    CHECK (e.numActiveSlots() == 0);
    CHECK (e.positionOf (0, -2) < 0.0);
}
