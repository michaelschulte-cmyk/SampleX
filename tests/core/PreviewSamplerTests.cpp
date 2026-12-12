#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/PreviewSampler.h"

#include <cmath>
#include <memory>
#include <vector>

using namespace samplex::core;
using Catch::Matchers::WithinAbs;

namespace
{
    struct Out
    {
        explicit Out (int n) : l (static_cast<size_t> (n), 0.0f), r (static_cast<size_t> (n), 0.0f) {}
        std::vector<float> l, r;
        float* ptrs[2] { l.data(), r.data() };
    };

    std::unique_ptr<AudioAsset> makeRamp (SamplePosition len, double rate)
    {
        auto a = std::make_unique<AudioAsset> (AssetId { 1 }, 1, len, rate, std::string {});
        for (SamplePosition i = 0; i < len; ++i)
            a->writePointer (0)[i] = static_cast<float> (i % 100) / 100.0f;
        a->publishFrames (len);
        return a;
    }
}

TEST_CASE ("note plays the source at unity rate after the short attack", "[preview]")
{
    auto ap = makeRamp (48'000, 48'000.0);
    auto& a = *ap;
    PreviewSampler p;
    p.prepare (48'000.0);
    p.noteOn (60, 1.0f);

    Out out (1000);
    p.render (&a, out.ptrs, 2, 1000);

    const int attack = static_cast<int> (0.002 * 48'000.0) + 1;
    for (int i = attack; i < 1000; ++i)
    {
        REQUIRE_THAT (out.l[static_cast<size_t> (i)], WithinAbs (a.channel (0)[i], 1e-6));
        REQUIRE (out.r[static_cast<size_t> (i)] == out.l[static_cast<size_t> (i)]); // mono → both sides
    }
    CHECK (std::abs (out.l[0]) < 0.05f); // no click at the start
}

TEST_CASE ("note-off fades out within the release time", "[preview]")
{
    AudioAsset a (AssetId { 1 }, 1, 48'000, 48'000.0, {});
    for (SamplePosition i = 0; i < 48'000; ++i)
        a.writePointer (0)[i] = 1.0f;
    a.publishFrames (48'000);

    PreviewSampler p;
    p.prepare (48'000.0);
    p.noteOn (60, 1.0f);
    Out warm (500);
    p.render (&a, warm.ptrs, 2, 500);

    p.noteOff (60);
    Out out (1000);
    p.render (&a, out.ptrs, 2, 1000);

    for (size_t i = 1; i < out.l.size(); ++i)
        REQUIRE (out.l[i] <= out.l[i - 1] + 1e-6f); // monotonic fade, no jump
    CHECK (out.l[600] == 0.0f);                    // silent after 10 ms (480 samples)
    CHECK (p.numActiveVoices() == 0);
}

TEST_CASE ("velocity-zero note-on acts as note-off", "[preview]")
{
    auto ap = makeRamp (48'000, 48'000.0);
    auto& a = *ap;
    PreviewSampler p;
    p.prepare (48'000.0);
    p.noteOn (60, 1.0f);
    p.noteOn (60, 0.0f);
    Out out (2000);
    p.render (&a, out.ptrs, 2, 2000);
    CHECK (p.numActiveVoices() == 0);
}

TEST_CASE ("playback never reads beyond the decoded frames", "[preview]")
{
    AudioAsset a (AssetId { 1 }, 1, 10'000, 48'000.0, {});
    for (SamplePosition i = 0; i < 10'000; ++i)
        a.writePointer (0)[i] = 1.0f;
    a.publishFrames (100);

    PreviewSampler p;
    p.prepare (48'000.0);
    p.noteOn (60, 1.0f);
    Out out (500);
    p.render (&a, out.ptrs, 2, 500);

    for (size_t i = 100; i < 500; ++i)
        REQUIRE (out.l[i] == 0.0f);
    CHECK (p.numActiveVoices() == 1); // waits for data instead of stopping
}

TEST_CASE ("different source rate is converted to the output rate", "[preview]")
{
    auto ap = makeRamp (44'100, 44'100.0);
    auto& a = *ap;
    PreviewSampler p;
    p.prepare (88'200.0);
    p.noteOn (60, 1.0f);
    Out out (4000);
    p.render (&a, out.ptrs, 2, 4000);
    // At half increment, output sample 2k corresponds to source sample k.
    CHECK_THAT (out.l[1000], WithinAbs (a.channel (0)[500], 1e-6));
}

TEST_CASE ("voice stealing keeps the voice count bounded", "[preview]")
{
    auto ap = makeRamp (48'000, 48'000.0);
    auto& a = *ap;
    PreviewSampler p;
    p.prepare (48'000.0);
    for (int n = 0; n < 40; ++n)
        p.noteOn (n, 1.0f);
    CHECK (p.numActiveVoices() == PreviewSampler::maxVoices);
    p.render (nullptr, nullptr, 0, 0); // no-op, no crash
}
