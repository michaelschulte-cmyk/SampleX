#include "samplex/core/SmartCut.h"

#include <algorithm>
#include <cmath>

namespace samplex::core
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    /** Small radix-2 FFT with precomputed twiddles; plain float math (std::complex
        multiplication without -ffast-math goes through a slow NaN-checking helper). */
    struct Fft
    {
        explicit Fft (size_t size) : n (size), cosTable (size / 2), sinTable (size / 2)
        {
            for (size_t i = 0; i < n / 2; ++i)
            {
                cosTable[i] = static_cast<float> (std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (n)));
                sinTable[i] = static_cast<float> (-std::sin (2.0 * pi * static_cast<double> (i) / static_cast<double> (n)));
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

    float monoAt (const AudioAsset& asset, SamplePosition i)
    {
        if (i < 0 || i >= asset.framesAvailable())
            return 0.0f;

        float sum = 0.0f;
        for (int c = 0; c < asset.numChannels(); ++c)
            sum += asset.channel (c)[i];
        return sum / static_cast<float> (asset.numChannels());
    }
}

std::vector<SamplePosition> SmartCut::findOnsets (const AudioAsset& asset, SourceRange range, const SmartCutSettings& s)
{
    constexpr int frameSize = 1024, hop = 256, bins = frameSize / 2;
    range.end = std::min (range.end, asset.framesAvailable());

    if (range.length() < frameSize)
        return {};

    // Hann window.
    std::vector<float> window (frameSize);
    for (int i = 0; i < frameSize; ++i)
        window[static_cast<size_t> (i)] = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * pi * i / frameSize));

    // Spectral flux novelty. Frame k is centred at range.start + k*hop.
    const auto numFrames = static_cast<size_t> (range.length() / hop + 1);
    std::vector<float> novelty (numFrames, 0.0f), prev (bins, 0.0f), mag (bins);
    std::vector<float> re (frameSize), im (frameSize);
    const Fft fft (frameSize);

    // Mono mix of the range once (frames outside the range read as silence).
    std::vector<float> mono (static_cast<size_t> (range.length()));
    for (SamplePosition i = 0; i < range.length(); ++i)
        mono[static_cast<size_t> (i)] = monoAt (asset, range.start + i);

    for (size_t k = 0; k < numFrames; ++k)
    {
        const auto centre = range.start + static_cast<SamplePosition> (k) * hop;

        for (int i = 0; i < frameSize; ++i)
        {
            const auto p = centre - frameSize / 2 + i - range.start;
            const float x = p >= 0 && p < range.length() ? mono[static_cast<size_t> (p)] : 0.0f;
            re[static_cast<size_t> (i)] = x * window[static_cast<size_t> (i)];
            im[static_cast<size_t> (i)] = 0.0f;
        }

        fft.perform (re, im);
        float flux = 0.0f;

        for (int b = 1; b < bins; ++b)
        {
            const auto bi = static_cast<size_t> (b);
            mag[bi] = std::log1p (100.0f * std::sqrt (re[bi] * re[bi] + im[bi] * im[bi]));
            flux += std::max (0.0f, mag[bi] - prev[bi]);
        }

        novelty[k] = flux;
        std::swap (prev, mag);
    }

    // Normalise.
    const float peak = *std::max_element (novelty.begin(), novelty.end());
    if (peak <= 1e-9f)
        return {};
    for (auto& v : novelty)
        v /= peak;

    // Adaptive threshold: local median + offset (lower offset = more sensitive).
    const float sensitivity = std::clamp (s.sensitivity, 0.0f, 1.0f);
    const float offset = 0.35f - 0.3f * sensitivity;        // 0.35 .. 0.05
    const int medianRadius = 8;                             // ±8 hops ≈ ±43 ms at 48 kHz
    const auto minGap = static_cast<SamplePosition> (std::max (1.0, s.minGapMs * 0.001 * asset.sampleRate()));
    std::vector<float> local;
    std::vector<double> energy;
    std::vector<SamplePosition> onsets;

    for (size_t k = 1; k + 1 < numFrames; ++k)
    {
        const bool isPeak = novelty[k] > novelty[k - 1] && novelty[k] >= novelty[k + 1];
        if (! isPeak)
            continue;

        local.clear();
        for (int d = -medianRadius; d <= medianRadius; ++d)
        {
            const auto j = static_cast<long> (k) + d;
            if (j >= 0 && j < static_cast<long> (numFrames))
                local.push_back (novelty[static_cast<size_t> (j)]);
        }
        std::nth_element (local.begin(), local.begin() + static_cast<long> (local.size() / 2), local.end());
        const float threshold = local[local.size() / 2] + offset;

        if (novelty[k] < threshold)
            continue;

        // Refine in the time domain. The flux peak lies within about one frame of the hit.
        // 1) find the sample where the energy ratio (next 64 / previous 512) is largest,
        // 2) walk to the first sample that rises clearly above the floor before it,
        // 3) step back a short pre-roll so the cut never lands inside the attack.
        const auto centre = range.start + static_cast<SamplePosition> (k) * hop;
        const auto from = std::max (range.start + 1, centre - frameSize);
        const auto to = std::min (range.end - 64, centre + frameSize / 2 + hop);

        if (to <= from)
            continue;

        const auto base = std::max (range.start, from - 512);
        const auto stop = std::min (range.end, to + 64);
        energy.assign (static_cast<size_t> (stop - base + 1), 0.0);
        for (auto p = base; p < stop; ++p)
        {
            const double x = monoAt (asset, p);
            energy[static_cast<size_t> (p - base + 1)] = energy[static_cast<size_t> (p - base)] + x * x;
        }
        const auto sum = [&] (SamplePosition a, SamplePosition b)
        {
            a = std::max (a, base);
            b = std::max (b, a);
            return energy[static_cast<size_t> (b - base)] - energy[static_cast<size_t> (a - base)];
        };

        SamplePosition rise = from;
        double bestRatio = 0.0;
        for (auto p = from; p < to; ++p)
        {
            const auto pre = std::max<SamplePosition> (1, p - std::max (base, p - 512));
            const double ratio = (sum (p, p + 64) / 64.0 + 1e-12) / (sum (p - 512, p) / static_cast<double> (pre) + 1e-12);
            if (ratio > bestRatio)
            {
                bestRatio = ratio;
                rise = p;
            }
        }

        const auto pre = std::max<SamplePosition> (1, rise - std::max (base, rise - 512));
        const double floorRms = std::sqrt (sum (rise - 512, rise) / static_cast<double> (pre));
        const auto level = static_cast<float> (4.0 * floorRms + 1e-5);
        SamplePosition first = rise;
        for (auto p = std::max (range.start, rise - 64); p < std::min (range.end, rise + 64); ++p)
            if (std::abs (monoAt (asset, p)) > level)
            {
                first = p;
                break;
            }

        const auto preRoll = static_cast<SamplePosition> (asset.sampleRate() * 0.00025);   // 0.25 ms
        SamplePosition cut = first - preRoll;

        if (s.snapToZeroCrossing)
        {
            // Only search backwards: moving the cut later could clip the attack.
            const auto snapWindow = static_cast<SamplePosition> (s.zeroCrossingWindowMs * 0.001 * asset.sampleRate());
            for (SamplePosition d = 0; d <= snapWindow && cut - d > range.start; ++d)
            {
                const float a = monoAt (asset, cut - d - 1), b = monoAt (asset, cut - d);
                if ((a <= 0.0f) != (b <= 0.0f) || b == 0.0f)
                {
                    cut -= d;
                    break;
                }
            }
        }

        cut = std::clamp (cut, range.start, range.end - 1);

        if (! onsets.empty() && cut - onsets.back() < minGap)
            continue;

        onsets.push_back (cut);
    }

    return onsets;
}

SamplePosition SmartCut::snapToZeroCrossing (const AudioAsset& asset, SamplePosition pos, SamplePosition window)
{
    for (SamplePosition d = 0; d <= window; ++d)
    {
        for (const auto p : { pos - d, pos + d })
        {
            const float a = monoAt (asset, p - 1), b = monoAt (asset, p);
            if ((a <= 0.0f && b > 0.0f) || (a >= 0.0f && b < 0.0f) || b == 0.0f)
                return p;
        }
    }

    return pos;
}

std::vector<SamplePosition> SmartCut::equalCuts (SourceRange range, int slices)
{
    std::vector<SamplePosition> cuts;
    slices = std::clamp (slices, 1, 4096);

    for (int i = 1; i < slices; ++i)
        cuts.push_back (range.start + range.length() * i / slices);

    return cuts;
}

std::vector<SamplePosition> SmartCut::beatCuts (SourceRange range, double sampleRate, double bpm, double beats)
{
    std::vector<SamplePosition> cuts;

    if (bpm <= 0.0 || beats <= 0.0 || sampleRate <= 0.0)
        return cuts;

    const double step = beats * 60.0 / bpm * sampleRate;

    for (double p = static_cast<double> (range.start) + step; p < static_cast<double> (range.end) && cuts.size() < 4096; p += step)
        cuts.push_back (static_cast<SamplePosition> (std::llround (p)));

    return cuts;
}

std::vector<SourceRange> SmartCut::cutsToRanges (SourceRange range, std::vector<SamplePosition> cuts, SamplePosition minLength)
{
    std::sort (cuts.begin(), cuts.end());
    std::vector<SourceRange> ranges;
    SamplePosition start = range.start;

    for (const auto c : cuts)
    {
        if (c - start < minLength || range.end - c < minLength)
            continue;
        ranges.push_back ({ start, c });
        start = c;
    }

    if (range.end - start > 0)
        ranges.push_back ({ start, range.end });

    return ranges;
}

} // namespace samplex::core
