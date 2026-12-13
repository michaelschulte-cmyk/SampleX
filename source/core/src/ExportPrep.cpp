#include "samplex/core/ExportPrep.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace samplex::core
{

ExportReport prepareExport (std::vector<std::vector<float>>& ch, const ExportOptions& o)
{
    ExportReport r;
    if (ch.empty() || ch[0].empty() || o.sampleRate <= 0.0)
    {
        r.silent = true;
        return r;
    }

    const auto frames = [&ch] { return ch[0].size(); };
    const auto peakAt = [&ch] (size_t i)
    {
        float p = 0.0f;
        for (const auto& c : ch)
            p = std::max (p, std::abs (c[i]));
        return p;
    };

    float peak = 0.0f;
    for (size_t i = 0; i < frames(); ++i)
        peak = std::max (peak, peakAt (i));
    if (peak <= 1e-6f)
    {
        r.silent = true;
        r.seconds = static_cast<double> (frames()) / o.sampleRate;
        return r;
    }

    // Trim: keep 5 ms before the first and 50 ms after the last sample above the threshold.
    if (o.trimSilence)
    {
        const float threshold = std::pow (10.0f, o.silenceDb / 20.0f);
        size_t first = 0, last = frames();
        while (first < frames() && peakAt (first) < threshold)
            ++first;
        while (last > first && peakAt (last - 1) < threshold)
            --last;
        const auto pre = static_cast<size_t> (o.sampleRate * 0.005), post = static_cast<size_t> (o.sampleRate * 0.05);
        first = first > pre ? first - pre : 0;
        last = std::min (frames(), last + post);
        if (first > 0 || last < frames())
        {
            for (auto& c : ch)
                c = std::vector<float> (c.begin() + static_cast<std::ptrdiff_t> (first), c.begin() + static_cast<std::ptrdiff_t> (last));
            r.trimmed = true;
        }
    }

    // Too short: repeat the whole take (Suno needs a minimum length).
    if (o.minSeconds > 0.0)
    {
        const auto minFrames = static_cast<size_t> (std::ceil (o.minSeconds * o.sampleRate));
        if (frames() < minFrames)
        {
            const auto len = frames();
            r.repeats = static_cast<int> ((minFrames + len - 1) / len);
            for (auto& c : ch)
            {
                std::vector<float> out;
                out.reserve (len * static_cast<size_t> (r.repeats));
                for (int k = 0; k < r.repeats; ++k)
                    out.insert (out.end(), c.begin(), c.begin() + static_cast<std::ptrdiff_t> (len));
                c = std::move (out);
            }
            r.looped = true;
        }
    }

    // Too long: cut with a short fade.
    if (o.maxSeconds > 0.0)
    {
        const auto maxFrames = static_cast<size_t> (o.maxSeconds * o.sampleRate);
        if (frames() > maxFrames)
        {
            const auto fade = std::min (maxFrames, static_cast<size_t> (o.fadeOutMs / 1000.0 * o.sampleRate));
            for (auto& c : ch)
            {
                c.resize (maxFrames);
                for (size_t i = 0; i < fade; ++i)
                    c[maxFrames - 1 - i] *= static_cast<float> (i) / static_cast<float> (fade);
            }
            r.cut = true;
        }
    }

    if (o.normalize)
    {
        peak = 0.0f;
        for (size_t i = 0; i < frames(); ++i)
            peak = std::max (peak, peakAt (i));
        if (peak > 1e-6f)
        {
            const float gain = std::pow (10.0f, o.peakDb / 20.0f) / peak;
            for (auto& c : ch)
                for (auto& v : c)
                    v *= gain;
            r.gainDb = 20.0f * std::log10 (gain);
        }
    }

    r.seconds = static_cast<double> (frames()) / o.sampleRate;
    return r;
}

} // namespace samplex::core
