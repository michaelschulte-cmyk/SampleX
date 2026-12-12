#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace samplex::core
{

/** Band-limited (windowed-sinc, Kaiser) interpolation for transparent sample playback.

    - At unity rate and integer positions the output equals the input exactly.
    - When reading faster than the source rate (ratio > 1, pitch up) the kernel cutoff is
      lowered to 1/ratio, so frequencies that would alias are attenuated. The kernel width
      grows with the ratio and is capped at maxSpan taps per side; above ratio 4 some
      aliasing is accepted (documented in VOICE_ENGINE.md).
    - Samples outside [0, length) are treated as silence.
    Real-time safe: no allocation; the table is built once at static initialisation. */
class SincInterpolator
{
public:
    static constexpr int halfTaps = 8;      // kernel half-width at unity cutoff
    static constexpr int maxSpan = 32;      // max taps per side (ratio up to 4 fully band-limited)
    static constexpr int resolution = 512;  // table points per unit

    /** Interpolates channel data at fractional position pos. ratio = source frames advanced
        per output sample (> 0). */
    static float read (const float* data, std::int64_t length, double pos, double ratio) noexcept
    {
        const auto n = static_cast<std::int64_t> (std::floor (pos));
        const double frac = pos - static_cast<double> (n);
        const double fc = ratio > 1.0 ? 1.0 / ratio : 1.0;

        if (fc >= 1.0 && frac == 0.0)
            return n >= 0 && n < length ? data[n] : 0.0f;

        const int span = std::min (maxSpan, static_cast<int> (std::ceil (halfTaps / fc)));
        double sum = 0.0;

        for (int k = -span + 1; k <= span; ++k)
        {
            const auto idx = n + k;

            if (idx < 0 || idx >= length)
                continue;

            const double x = std::abs ((static_cast<double> (k) - frac) * fc);
            sum += static_cast<double> (data[idx]) * kernel (x);
        }

        return static_cast<float> (sum * fc);
    }

    /** Windowed sinc for x >= 0 (0 beyond halfTaps), linearly interpolated from the table. */
    static double kernel (double x) noexcept
    {
        const double t = x * resolution;
        const auto i = static_cast<int> (t);

        if (i >= tableSize - 1)
            return 0.0;

        const double f = t - i;
        const auto& tab = table();
        return tab[static_cast<size_t> (i)] + f * (tab[static_cast<size_t> (i) + 1] - tab[static_cast<size_t> (i)]);
    }

private:
    static constexpr int tableSize = halfTaps * resolution + 2;

    static const std::array<double, tableSize>& table() noexcept
    {
        static const auto t = []
        {
            std::array<double, tableSize> tab {};
            constexpr double beta = 8.6;
            const double i0Beta = besselI0 (beta);

            for (int i = 0; i < tableSize; ++i)
            {
                const double x = static_cast<double> (i) / resolution;

                if (x >= halfTaps)
                {
                    tab[static_cast<size_t> (i)] = 0.0;
                    continue;
                }

                const double pix = 3.14159265358979323846 * x;
                const double sinc = x == 0.0 ? 1.0 : std::sin (pix) / pix;
                const double r = x / halfTaps;
                const double window = besselI0 (beta * std::sqrt (1.0 - r * r)) / i0Beta;
                tab[static_cast<size_t> (i)] = sinc * window;
            }

            return tab;
        }();

        return t;
    }

    static double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;

        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;

            if (term < 1e-12 * sum)
                break;
        }

        return sum;
    }
};

} // namespace samplex::core
