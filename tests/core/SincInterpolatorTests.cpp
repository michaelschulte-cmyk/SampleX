#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "samplex/core/SincInterpolator.h"

#include <cmath>
#include <vector>

using namespace samplex::core;
using Catch::Matchers::WithinAbs;

namespace
{
    std::vector<float> sine (double freq, double rate, int n, double amp = 0.5)
    {
        std::vector<float> v (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i)
            v[static_cast<size_t> (i)] = static_cast<float> (amp * std::sin (2.0 * 3.14159265358979323846 * freq * i / rate));
        return v;
    }

    double rms (const std::vector<float>& v, size_t from, size_t to)
    {
        double s = 0.0;
        for (size_t i = from; i < to; ++i)
            s += static_cast<double> (v[i]) * v[i];
        return std::sqrt (s / static_cast<double> (to - from));
    }
}

TEST_CASE ("unity rate at integer positions is bit-exact", "[sinc]")
{
    const auto x = sine (1000.0, 48000.0, 1000);
    for (int i = 0; i < 1000; ++i)
        REQUIRE (SincInterpolator::read (x.data(), 1000, i, 1.0) == x[static_cast<size_t> (i)]);
}

TEST_CASE ("kernel is a proper interpolator (1 at 0, 0 at integers)", "[sinc]")
{
    CHECK_THAT (SincInterpolator::kernel (0.0), WithinAbs (1.0, 1e-9));
    for (int k = 1; k < SincInterpolator::halfTaps; ++k)
        CHECK_THAT (SincInterpolator::kernel (k), WithinAbs (0.0, 1e-6));
}

TEST_CASE ("fractional reading reconstructs a band-limited sine accurately", "[sinc]")
{
    const double rate = 48000.0;
    const auto x = sine (1000.0, rate, 4000);
    double maxErr = 0.0;

    for (int i = 0; i < 1000; ++i)
    {
        const double pos = 1000.0 + i * 0.37;
        const double expected = 0.5 * std::sin (2.0 * 3.14159265358979323846 * 1000.0 * pos / rate);
        maxErr = std::max (maxErr, std::abs (SincInterpolator::read (x.data(), 4000, pos, 0.37) - expected));
    }

    CHECK (maxErr < 1e-4); // < -86 dB relative to full scale
}

TEST_CASE ("pitching up attenuates components that would alias", "[sinc]")
{
    // 18 kHz at 48 kHz read at ratio 2 would alias to 12 kHz without band-limiting.
    const double rate = 48000.0;
    const auto x = sine (18000.0, rate, 20000, 0.5);
    std::vector<float> out (8000);

    for (size_t i = 0; i < out.size(); ++i)
        out[i] = SincInterpolator::read (x.data(), 20000, 1000.0 + static_cast<double> (i) * 2.0 + 0.3, 2.0);

    const double level = rms (out, 100, out.size() - 100);
    const double inputRms = 0.5 / std::sqrt (2.0);
    CHECK (20.0 * std::log10 (level / inputRms) < -60.0);
}

TEST_CASE ("pitching up keeps in-band content", "[sinc]")
{
    const double rate = 48000.0;
    const auto x = sine (1000.0, rate, 20000, 0.5);
    std::vector<float> out (8000);

    for (size_t i = 0; i < out.size(); ++i)
        out[i] = SincInterpolator::read (x.data(), 20000, 1000.0 + static_cast<double> (i) * 2.0 + 0.3, 2.0);

    const double level = rms (out, 100, out.size() - 100);
    CHECK_THAT (20.0 * std::log10 (level / (0.5 / std::sqrt (2.0))), WithinAbs (0.0, 0.1));
}
