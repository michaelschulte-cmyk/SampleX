#pragma once

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace samplex::core
{

/** Small radix-2 FFT with precomputed twiddles; plain float math (std::complex
    multiplication without -ffast-math goes through a slow NaN-checking helper). */
inline constexpr double fftPi = 3.14159265358979323846;

struct Fft
{
    explicit Fft (size_t size) : n (size), cosTable (size / 2), sinTable (size / 2)
    {
        for (size_t i = 0; i < n / 2; ++i)
        {
            cosTable[i] = static_cast<float> (std::cos (2.0 * fftPi * static_cast<double> (i) / static_cast<double> (n)));
            sinTable[i] = static_cast<float> (-std::sin (2.0 * fftPi * static_cast<double> (i) / static_cast<double> (n)));
        }
    }

    void perform (std::vector<float>& re, std::vector<float>& im) const
    {
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
            {
                std::swap (re[i], re[j]);
                std::swap (im[i], im[j]);
            }
        }

        for (size_t len = 2; len <= n; len <<= 1)
        {
            const size_t half = len / 2, step = n / len;
            for (size_t i = 0; i < n; i += len)
                for (size_t k = 0; k < half; ++k)
                {
                    const float wr = cosTable[k * step], wi = sinTable[k * step];
                    const size_t u = i + k, v = u + half;
                    const float tr = re[v] * wr - im[v] * wi;
                    const float ti = re[v] * wi + im[v] * wr;
                    re[v] = re[u] - tr;
                    im[v] = im[u] - ti;
                    re[u] += tr;
                    im[u] += ti;
                }
        }
    }

    size_t n;
    std::vector<float> cosTable, sinTable;
};


} // namespace samplex::core
