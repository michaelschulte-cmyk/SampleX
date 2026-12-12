#include "samplex/core/Analysis.h"

#include "samplex/core/Fft.h"
#include "samplex/core/SmartCut.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace samplex::core
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    float monoAt (const AudioAsset& a, SamplePosition i)
    {
        if (i < 0 || i >= a.framesAvailable())
            return 0.0f;
        float s = 0.0f;
        for (int c = 0; c < a.numChannels(); ++c)
            s += a.channel (c)[i];
        return s / static_cast<float> (a.numChannels());
    }
}

const char* hitClassName (HitClass c) noexcept
{
    switch (c)
    {
        case HitClass::kick:  return "Kick";
        case HitClass::snare: return "Snare";
        case HitClass::hat:   return "Hat";
        case HitClass::perc:  return "Perc";
        case HitClass::tonal: return "Tone";
    }
    return "Perc";
}

const char* keyName (int root, bool minor) noexcept
{
    static const char* major[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const char* minorNames[] = { "Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm" };
    if (root < 0 || root > 11)
        return "?";
    return minor ? minorNames[root] : major[root];
}

Hit classifyHit (const AudioAsset& a, SamplePosition onset, SamplePosition nextOnset)
{
    Hit h;
    h.position = onset;
    const double rate = a.sampleRate();

    // Spectrum of ~46 ms after the onset (2048 points at 44.1/48 kHz, scaled for other rates).
    size_t n = 2048;
    while (static_cast<double> (n) / rate > 0.06 && n > 512) n /= 2;
    while (static_cast<double> (n) / rate < 0.035) n *= 2;

    std::vector<float> re (n), im (n, 0.0f);
    float peak = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        const auto p = onset + static_cast<SamplePosition> (i);
        const float x = p < nextOnset ? monoAt (a, p) : 0.0f;
        peak = std::max (peak, std::abs (x));
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (n));
        re[i] = static_cast<float> (x * w);
    }
    Fft (n).perform (re, im);

    // Low-band attack: energy below ~150 Hz in the 20 ms after the onset against the 20 ms
    // before. A kick brings its own low end; a hat over the tail of a kick does not.
    {
        const double coef = std::exp (-2.0 * fftPi * 150.0 / rate);
        const auto win = static_cast<SamplePosition> (rate * 0.02);
        double s1 = 0.0, s2 = 0.0, eb = 0.0, ea = 0.0;
        for (auto p = onset - 3 * win; p < onset + win; ++p)
        {
            s1 = monoAt (a, p) * (1.0 - coef) + s1 * coef;
            s2 = s1 * (1.0 - coef) + s2 * coef;
            if (p >= onset - win && p < onset) eb += s2 * s2;
            if (p >= onset) ea += s2 * s2;
        }
        h.lowAttack = ea > 4.0 * eb + 1e-9 * static_cast<double> (win);
    }

    double total = 0.0, low = 0.0, high = 0.0, weighted = 0.0, logSum = 0.0, upper = 0.0, upperWeighted = 0.0;
    int counted = 0;
    for (size_t b = 1; b < n / 2; ++b)
    {
        const double f = static_cast<double> (b) * rate / static_cast<double> (n);
        const double e = static_cast<double> (re[b]) * re[b] + static_cast<double> (im[b]) * im[b];
        total += e;
        weighted += e * f;
        if (f < 150.0) low += e;
        if (f > 6000.0) high += e;
        if (f >= 150.0) { upper += e; upperWeighted += e * f; }
        if (f > 100.0 && f < 16000.0)
        {
            logSum += std::log (e + 1e-20);
            ++counted;
        }
    }

    double arith = 0.0;
    for (size_t b = 1; b < n / 2; ++b)
    {
        const double f = static_cast<double> (b) * rate / static_cast<double> (n);
        if (f > 100.0 && f < 16000.0)
            arith += static_cast<double> (re[b]) * re[b] + static_cast<double> (im[b]) * im[b];
    }

    h.strength = peak;
    if (total > 1e-18)
    {
        h.centroidHz = static_cast<float> (weighted / total);
        h.lowRatio = static_cast<float> (low / total);
        h.highRatio = upper > 1e-18 ? static_cast<float> (high / upper) : 0.0f;
        arith /= std::max (1, counted);
        h.flatness = arith > 1e-20 ? static_cast<float> (std::exp (logSum / std::max (1, counted)) / arith) : 0.0f;
    }

    // Decay: time until the 5 ms RMS falls below 10 % (-20 dB) of its maximum, up to 600 ms.
    const auto win = std::max<SamplePosition> (16, static_cast<SamplePosition> (rate * 0.005));
    const auto limit = std::min (nextOnset, onset + static_cast<SamplePosition> (rate * 0.6));
    double maxRms = 0.0;
    SamplePosition end = limit, peakAt = onset;
    for (auto p = onset; p + win <= limit; p += win)
    {
        double s = 0.0;
        for (SamplePosition i = 0; i < win; ++i)
        {
            const float x = monoAt (a, p + i);
            s += static_cast<double> (x) * x;
        }
        const double rms = std::sqrt (s / static_cast<double> (win));
        if (rms > maxRms)
        {
            maxRms = rms;
            peakAt = p + win;
        }
        else if (rms < 0.1 * maxRms)
        {
            end = p;
            break;
        }
    }
    h.decayMs = static_cast<float> (1000.0 * static_cast<double> (end - onset) / rate);
    h.attackMs = static_cast<float> (1000.0 * static_cast<double> (peakAt - onset) / rate);

    // Rules (heuristics, tested on synthetic hits; see docs/FLIP_ENGINE.md). A kick needs a
    // low-band attack; the other classes are judged above 150 Hz, so the tail of an earlier
    // kick does not turn a hi-hat into a kick.
    const float upperCentroid = upper > 1e-18 ? static_cast<float> (upperWeighted / upper) : 0.0f;
    if (h.lowAttack && h.attackMs < 30.0f && h.lowRatio > 0.3f && h.centroidHz < 1500.0f)
    {
        h.cls = HitClass::kick;
        return h;
    }

    h.centroidHz = upperCentroid;
    if (h.highRatio > 0.5f && h.centroidHz > 6000.0f && (h.decayMs < 120.0f || h.centroidHz > 9000.0f))
        h.cls = HitClass::hat;
    else if (h.flatness < 0.02f && (h.decayMs > 250.0f || h.attackMs > 30.0f))
        h.cls = HitClass::tonal;
    else if (h.flatness > 0.08f && h.centroidHz > 900.0f && h.centroidHz < 7000.0f)
        h.cls = HitClass::snare;
    else
        h.cls = HitClass::perc;

    return h;
}

namespace
{
    /** Low-band onsets (kick drums, bass). Broadband spectral flux under-weights them,
        because a kick changes only a few low bins; this pass looks at the energy below
        ~150 Hz alone. Returns positions slightly before the rise, never after it. */
    std::vector<SamplePosition> lowBandOnsets (const AudioAsset& a, SourceRange range)
    {
        const double rate = a.sampleRate();
        const auto hop = std::max<SamplePosition> (32, static_cast<SamplePosition> (std::lround (rate / 375.0)));
        const double coef = std::exp (-2.0 * pi * 150.0 / rate);

        std::vector<float> lp (static_cast<size_t> (range.length()));
        double s1 = 0.0, s2 = 0.0;
        for (SamplePosition i = 0; i < range.length(); ++i)
        {
            s1 = monoAt (a, range.start + i) * (1.0 - coef) + s1 * coef;
            s2 = s1 * (1.0 - coef) + s2 * coef;
            lp[static_cast<size_t> (i)] = static_cast<float> (s2);
        }

        // Energy in 20 ms windows before and after each hop position (one period of 50 Hz,
        // so the ripple of a low sine does not look like a new hit).
        const auto win = static_cast<SamplePosition> (rate * 0.02);
        std::vector<double> cum (lp.size() + 1, 0.0);
        for (size_t i = 0; i < lp.size(); ++i)
            cum[i + 1] = cum[i] + static_cast<double> (lp[i]) * lp[i];
        const auto energy = [&] (SamplePosition from, SamplePosition to)
        {
            from = std::clamp<SamplePosition> (from, 0, static_cast<SamplePosition> (lp.size()));
            to = std::clamp<SamplePosition> (to, from, static_cast<SamplePosition> (lp.size()));
            return to > from ? (cum[static_cast<size_t> (to)] - cum[static_cast<size_t> (from)]) / static_cast<double> (to - from) : 0.0;
        };

        double maxE = 0.0;
        const auto frames = static_cast<size_t> (range.length() / hop);
        std::vector<double> after (frames), ratio (frames);
        for (size_t k = 0; k < frames; ++k)
        {
            const auto p = static_cast<SamplePosition> (k) * hop;
            after[k] = energy (p, p + win);
            maxE = std::max (maxE, after[k]);
        }

        std::vector<SamplePosition> out;
        if (maxE <= 1e-12)
            return out;

        for (size_t k = 0; k < frames; ++k)
        {
            const auto p = static_cast<SamplePosition> (k) * hop;
            ratio[k] = after[k] / (energy (p - win, p) + maxE * 1e-5);
        }

        const auto gapFrames = static_cast<size_t> (std::ceil (0.08 * rate / static_cast<double> (hop)));
        const auto peakSpan = static_cast<size_t> (std::max<SamplePosition> (1, win / hop));
        size_t last = 0;
        bool any = false;
        for (size_t k = 1; k < frames; ++k)
        {
            if (ratio[k] < 4.0 || after[k] < maxE * 0.03)
                continue;
            // The full signal must rise too: a falling kick pitch moving into the band is no hit.
            {
                const auto c = range.start + static_cast<SamplePosition> (k) * hop;
                double fa = 0.0, fb = 0.0;
                for (SamplePosition i = 0; i < win; ++i)
                {
                    const double xa = monoAt (a, c + i), xb = monoAt (a, c - win + i);
                    fa += xa * xa;
                    fb += xb * xb;
                }
                if (fa < 2.0 * fb)
                    continue;
            }
            bool isPeak = true;
            for (size_t j = (k > peakSpan ? k - peakSpan : 0); j <= std::min (frames - 1, k + peakSpan) && isPeak; ++j)
                isPeak = j == k || ratio[j] < ratio[k] || (ratio[j] == ratio[k] && j > k);
            if (! isPeak || (any && k - last < gapFrames))
                continue;

            // First sample of the rise: |lp| above 4x the RMS of the window before.
            const auto centre = static_cast<SamplePosition> (k) * hop;
            const double floorRms = std::sqrt (energy (centre - win, centre) + maxE * 1e-6);
            auto pos = range.start + centre;
            for (auto i = std::max<SamplePosition> (0, centre - hop); i < std::min<SamplePosition> (static_cast<SamplePosition> (lp.size()), centre + win); ++i)
                if (std::abs (lp[static_cast<size_t> (i)]) > 4.0 * floorRms)
                {
                    pos = range.start + i;
                    break;
                }

            // The two-pole low-pass lags by ~2 / (2 pi 150 Hz); then 0.25 ms pre-roll.
            pos -= static_cast<SamplePosition> (rate * (2.0 / (2.0 * pi * 150.0) + 0.00025));
            pos = std::max (range.start, pos);

            // Backward-only zero-crossing snap within 1 ms.
            const auto limit = std::max (range.start, pos - static_cast<SamplePosition> (rate * 0.001));
            for (auto p = pos; p > limit; --p)
                if ((monoAt (a, p - 1) <= 0.0f) != (monoAt (a, p) <= 0.0f))
                {
                    pos = p;
                    break;
                }

            out.push_back (pos);
            last = k;
            any = true;
        }
        return out;
    }

    void estimateTempo (const AudioAsset& a, SampleAnalysis& out)
    {
        const auto nov = SmartCut::novelty (a, out.range);
        if (nov.size() < 64)
            return;

        const double hopSeconds = static_cast<double> (SmartCut::noveltyHop) / a.sampleRate();
        const auto lagFor = [hopSeconds] (double bpm) { return 60.0 / bpm / hopSeconds; };
        const auto minLag = static_cast<size_t> (std::floor (lagFor (180.0)));
        const auto maxLag = std::min (nov.size() / 2, static_cast<size_t> (std::ceil (lagFor (70.0))));
        if (maxLag <= minLag + 2)
            return;

        // Mean-removed novelty, autocorrelation.
        const double mean = std::accumulate (nov.begin(), nov.end(), 0.0) / static_cast<double> (nov.size());
        std::vector<double> x (nov.size());
        for (size_t i = 0; i < nov.size(); ++i)
            x[i] = nov[i] - mean;

        std::vector<double> ac (maxLag * 4 + 2, 0.0);
        for (size_t lag = 1; lag < ac.size() && lag < x.size(); ++lag)
        {
            double s = 0.0;
            for (size_t i = 0; i + lag < x.size(); ++i)
                s += x[i] * x[i + lag];
            ac[lag] = s / static_cast<double> (x.size() - lag);
        }

        // Score with the double period as support (beat vs half-beat ambiguity).
        size_t best = 0;
        double bestScore = -1e30;
        for (size_t lag = minLag; lag <= maxLag; ++lag)
        {
            // Comb over the first four multiples of the period (a beat repeats at 2, 3, 4
            // beats, a wrong 1.5-beat period only at some of them), times a log-Gaussian
            // tempo prior around 120 BPM, one octave wide (as in D. Ellis, "Beat Tracking
            // by Dynamic Programming", 2007).
            double comb = 0.0;
            int terms = 0;
            for (size_t m = 1; m <= 4 && m * lag < ac.size() && m * lag < x.size() / 2; ++m, ++terms)
                comb += ac[m * lag];
            const double bpmHere = 60.0 / (static_cast<double> (lag) * hopSeconds);
            const double octaves = std::log2 (bpmHere / 120.0);
            const double score = (terms > 0 ? comb / terms : 0.0) * std::exp (-0.5 * octaves * octaves);
            if (score > bestScore)
            {
                bestScore = score;
                best = lag;
            }
        }

        if (best == 0 || bestScore <= 0.0)
            return;

        // Parabolic refinement.
        double lag = static_cast<double> (best);
        if (best > minLag && best < maxLag)
        {
            const double l = ac[best - 1], c = ac[best], r = ac[best + 1];
            const double d = l - 2.0 * c + r;
            if (std::abs (d) > 1e-12)
                lag += std::clamp (0.5 * (l - r) / d, -0.5, 0.5);
        }

        double bpm = 60.0 / (lag * hopSeconds);

        // Loop prior: a whole number of beats (in steps of 4) within 3 %.
        const double seconds = static_cast<double> (out.range.length()) / a.sampleRate();
        const double beats = seconds * bpm / 60.0;
        for (const double whole : { 4.0, 8.0, 16.0, 32.0, 64.0, 2.0, 12.0, 24.0 })
            if (std::abs (beats - whole) / whole < 0.03)
            {
                bpm = whole * 60.0 / seconds;
                break;
            }

        out.bpm = bpm;
        out.beatFrames = 60.0 / bpm * a.sampleRate();
        // Confidence: normalised autocorrelation at the beat period (1 = the novelty repeats
        // exactly every beat). Sustained material has a weak, irregular novelty and scores low.
        double energy0 = 0.0;
        for (const double v : x)
            energy0 += v * v;
        energy0 /= static_cast<double> (x.size());
        out.tempoConfidence = static_cast<float> (std::clamp (ac[best] / (energy0 + 1e-12), 0.0, 1.0));

        // Below 0.2 there is no steady pulse (measured: synthetic loops 0.33-0.81, sustained
        // chords 0.13): keep no grid rather than a wrong one.
        if (out.tempoConfidence < 0.2f)
        {
            out.bpm = 0.0;
            out.beatFrames = 0.0;
        }
    }

    void estimateKey (const AudioAsset& a, SampleAnalysis& out)
    {
        constexpr size_t n = 8192;
        const auto hop = static_cast<SamplePosition> (n / 2);
        const auto maxFrames = static_cast<SamplePosition> (a.sampleRate() * 120.0); // first 2 minutes
        const auto end = std::min (out.range.end, out.range.start + maxFrames);
        std::array<double, 12> chroma {};
        std::vector<float> re (n), im (n);
        const Fft fft (n);

        for (auto start = out.range.start; start + static_cast<SamplePosition> (n) <= end; start += hop)
        {
            for (size_t i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (n));
                re[i] = static_cast<float> (monoAt (a, start + static_cast<SamplePosition> (i)) * w);
                im[i] = 0.0f;
            }
            fft.perform (re, im);
            for (size_t b = 1; b < n / 2; ++b)
            {
                const double f = static_cast<double> (b) * a.sampleRate() / static_cast<double> (n);
                if (f < 65.0 || f > 2100.0)
                    continue;
                const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
                const auto pc = static_cast<size_t> ((static_cast<int> (std::lround (midi)) % 12 + 12) % 12);
                chroma[pc] += std::sqrt (static_cast<double> (re[b]) * re[b] + static_cast<double> (im[b]) * im[b]);
            }
        }

        const double total = std::accumulate (chroma.begin(), chroma.end(), 0.0);
        if (total <= 1e-9)
            return;

        // Krumhansl-Kessler profiles.
        const double majorP[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        const double minorP[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        const auto correlate = [&chroma] (const double* profile, int root)
        {
            double mx = 0.0, my = 0.0;
            for (int i = 0; i < 12; ++i) { mx += chroma[static_cast<size_t> (i)]; my += profile[i]; }
            mx /= 12.0; my /= 12.0;
            double sxy = 0.0, sxx = 0.0, syy = 0.0;
            for (int i = 0; i < 12; ++i)
            {
                const double xv = chroma[static_cast<size_t> ((i + root) % 12)] - mx, yv = profile[i] - my;
                sxy += xv * yv; sxx += xv * xv; syy += yv * yv;
            }
            return sxy / std::sqrt (sxx * syy + 1e-20);
        };

        double best = -2.0, second = -2.0;
        for (int root = 0; root < 12; ++root)
            for (const bool isMinor : { false, true })
            {
                const double r = correlate (isMinor ? minorP : majorP, root);
                if (r > best)
                {
                    second = best;
                    best = r;
                    out.keyRoot = root;
                    out.minor = isMinor;
                }
                else if (r > second)
                    second = r;
            }

        out.keyConfidence = static_cast<float> (std::clamp (best, 0.0, 1.0) * std::clamp ((best - second) * 5.0, 0.0, 1.0));
    }
}

SampleAnalysis analyseSample (const AudioAsset& a, SourceRange range)
{
    SampleAnalysis out;
    range.start = std::clamp<SamplePosition> (range.start, 0, a.framesAvailable());
    range.end = std::clamp<SamplePosition> (range.end, range.start, a.framesAvailable());
    out.range = range;
    out.sampleRate = a.sampleRate();

    if (range.length() < 2048)
        return out;

    SmartCutSettings s;
    s.sensitivity = 0.55f;
    s.snapToZeroCrossing = true;
    auto onsets = SmartCut::findOnsets (a, range, s);

    // Merge the low-band pass: a kick under a hat or a snare tail is still a hit of its own.
    const auto near = static_cast<SamplePosition> (a.sampleRate() * 0.04);
    for (const auto p : lowBandOnsets (a, range))
    {
        const auto it = std::lower_bound (onsets.begin(), onsets.end(), p);
        const bool close = (it != onsets.end() && *it - p < near) || (it != onsets.begin() && p - *(it - 1) < near);
        if (close)
        {
            // Keep the earlier position: a cut must never land after the attack.
            if (it != onsets.end() && *it - p < near && *it > p)
                *it = p;
        }
        else
            onsets.insert (it, p);
    }

    // A sample that starts with a hit: the start itself is the first hit.
    {
        double startEnergy = 0.0, peak = 0.0;
        const auto probe = std::min<SamplePosition> (range.length(), static_cast<SamplePosition> (a.sampleRate() * 0.01));
        for (SamplePosition i = 0; i < probe; ++i)
            startEnergy = std::max (startEnergy, static_cast<double> (std::abs (monoAt (a, range.start + i))));
        for (auto i = range.start; i < range.end; i += 16)
            peak = std::max (peak, static_cast<double> (std::abs (monoAt (a, i))));
        if (startEnergy > 0.1 * peak && (onsets.empty() || onsets.front() - range.start > near))
            onsets.insert (onsets.begin(), range.start);
    }

    for (size_t i = 0; i < onsets.size(); ++i)
    {
        const auto next = i + 1 < onsets.size() ? onsets[i + 1] : range.end;
        out.hits.push_back (classifyHit (a, onsets[i], next));
    }

    estimateTempo (a, out);
    estimateKey (a, out);

    // Grid origin: the strongest of the first few hits that is a kick, else the first hit.
    out.firstBeat = out.hits.empty() ? range.start : out.hits.front().position;
    for (size_t i = 0; i < std::min<size_t> (4, out.hits.size()); ++i)
        if (out.hits[i].cls == HitClass::kick)
        {
            out.firstBeat = out.hits[i].position;
            break;
        }

    // Drum loop decision.
    if (out.hits.size() >= 4)
    {
        const int drums = out.count (HitClass::kick) + out.count (HitClass::snare) + out.count (HitClass::hat);
        const int tonal = out.count (HitClass::tonal);
        out.drumConfidence = static_cast<float> (drums) / static_cast<float> (out.hits.size());
        out.drumLoop = out.drumConfidence >= 0.6f && tonal * 4 < static_cast<int> (out.hits.size());
    }

    if (out.drumLoop)
        out.keyConfidence *= 0.3f; // drums rarely carry a key

    return out;
}

} // namespace samplex::core
