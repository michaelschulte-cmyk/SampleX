#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/ExportPrep.h"

#include <algorithm>
#include <cmath>

using namespace samplex::core;

namespace
{
    std::vector<std::vector<float>> tone (double rate, double silenceBefore, double seconds, double silenceAfter, float level)
    {
        const auto pre = static_cast<size_t> (silenceBefore * rate), n = static_cast<size_t> (seconds * rate), post = static_cast<size_t> (silenceAfter * rate);
        std::vector<std::vector<float>> ch (2, std::vector<float> (pre + n + post, 0.0f));
        for (size_t i = 0; i < n; ++i)
            ch[0][pre + i] = ch[1][pre + i] = level * static_cast<float> (std::sin (2.0 * 3.14159265358979 * 440.0 * static_cast<double> (i) / rate));
        return ch;
    }

    float peakOf (const std::vector<std::vector<float>>& ch)
    {
        float p = 0.0f;
        for (const auto& c : ch)
            for (const auto v : c)
                p = std::max (p, std::abs (v));
        return p;
    }
}

TEST_CASE ("export trims silence, loops short takes to the minimum and normalises", "[export]")
{
    auto ch = tone (48000.0, 1.0, 2.0, 1.5, 0.25f);
    ExportOptions o;
    o.sampleRate = 48000.0;
    const auto r = prepareExport (ch, o);
    CHECK (r.trimmed);
    CHECK (r.looped);
    CHECK (r.repeats == 3);           // 2.055 s take -> 3 repeats >= 6 s
    CHECK (r.seconds >= 6.0);
    CHECK (r.seconds < 6.5);
    CHECK_THAT (peakOf (ch), Catch::Matchers::WithinAbs (std::pow (10.0, -1.0 / 20.0), 1e-4));
    CHECK (ch[0].size() == ch[1].size());
}

TEST_CASE ("export cuts long material at the limit with a fade", "[export]")
{
    auto ch = tone (44100.0, 0.0, 70.0, 0.0, 0.5f);
    ExportOptions o;
    o.sampleRate = 44100.0;
    o.maxSeconds = 60.0;
    const auto r = prepareExport (ch, o);
    CHECK (r.cut);
    CHECK_FALSE (r.looped);
    CHECK_THAT (r.seconds, Catch::Matchers::WithinAbs (60.0, 1e-6));
    CHECK (std::abs (ch[0].back()) < 1e-3f);
}

TEST_CASE ("silent export is reported, not normalised", "[export]")
{
    std::vector<std::vector<float>> ch (2, std::vector<float> (48000, 0.0f));
    ExportOptions o;
    const auto r = prepareExport (ch, o);
    CHECK (r.silent);
}
