#include "samplex/core/SourceDna.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace samplex::core
{

namespace
{
    float clampFinite (float v, float lo, float hi, float fallback) noexcept
    {
        return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
    }

    constexpr double pi = 3.14159265358979323846;

    double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

    /** Reproducible noise (xorshift64*). */
    struct Rng
    {
        explicit Rng (std::uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull) { if (s == 0) s = 1; }
        std::uint64_t next() noexcept
        {
            s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
            return s * 2685821657736338717ull;
        }
        double uniform() noexcept { return static_cast<double> (next() >> 11) * (1.0 / 9007199254740992.0); } // 0 .. 1
        double bipolar() noexcept { return 2.0 * uniform() - 1.0; }
        double gauss() noexcept { return (uniform() + uniform() + uniform() + uniform() - 2.0) * 1.7320508; } // approx. unit variance
        std::uint64_t s;
    };

    /** RBJ biquad, transposed direct form II, double precision (offline). */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void set (double nb0, double nb1, double nb2, double na0, double na1, double na2)
        {
            b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
        }

        static double w0 (double f, double rate) { return 2.0 * pi * std::min (f, 0.49 * rate) / rate; }

        static Biquad lowpass (double f, double q, double rate)
        {
            Biquad b; const double w = w0 (f, rate), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            b.set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); return b;
        }
        static Biquad highpass (double f, double q, double rate)
        {
            Biquad b; const double w = w0 (f, rate), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            b.set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); return b;
        }
        static Biquad bandpass (double f, double q, double rate)
        {
            Biquad b; const double w = w0 (f, rate), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            b.set (al, 0, -al, 1 + al, -2 * c, 1 - al); return b;
        }
        static Biquad peak (double f, double q, double gainDb, double rate)
        {
            Biquad b; const double A = std::pow (10.0, gainDb / 40.0), w = w0 (f, rate), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            b.set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); return b;
        }
        static Biquad lowShelf (double f, double gainDb, double rate)
        {
            Biquad b; const double A = std::pow (10.0, gainDb / 40.0), w = w0 (f, rate), c = std::cos (w);
            const double al = std::sin (w) / 2.0 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * al;
            b.set (A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
                   (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
            return b;
        }
    };

    /** First-order section from an analogue zero/pole pair H(s) = (1 + s tz) / (1 + s tp),
        bilinear transform. Used for the tape record and playback equalisation time constants. */
    struct FirstOrder
    {
        double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;

        FirstOrder (double tz, double tp, double rate)
        {
            const double k = 2.0 * rate;
            const double d = 1.0 + k * tp;
            b0 = (1.0 + k * tz) / d;
            b1 = (1.0 - k * tz) / d;
            a1 = (1.0 - k * tp) / d;
        }

        double process (double x) noexcept
        {
            const double y = b0 * x + b1 * x1 - a1 * y1;
            x1 = x; y1 = y;
            return y;
        }
    };

    /** Linear-phase FIR from a magnitude response (frequency sampling, Blackman window).
        Used for the playback-head losses, whose shape comes from closed formulas. */
    std::vector<double> firFromMagnitude (const std::function<double (double)>& magnitude, double rate, int taps)
    {
        const int n = taps | 1, m = n / 2;
        std::vector<double> h (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i)
        {
            double sum = magnitude (0.0);
            for (int k = 1; k <= m; ++k)
                sum += 2.0 * magnitude (rate * k / n) * std::cos (2.0 * pi * k * (i - m) / n);
            const double w = 0.42 - 0.5 * std::cos (2.0 * pi * i / (n - 1)) + 0.08 * std::cos (4.0 * pi * i / (n - 1));
            h[static_cast<size_t> (i)] = sum / n * w;
        }
        // Unity gain at DC.
        double dc = 0.0;
        for (const auto v : h) dc += v;
        for (auto& v : h) v *= magnitude (0.0) / dc;
        return h;
    }

    void convolve (std::vector<float>& x, const std::vector<double>& h)
    {
        const auto n = x.size();
        const auto m = h.size() / 2;
        std::vector<float> out (n);
        for (size_t i = 0; i < n; ++i)
        {
            double sum = 0.0;
            const size_t k0 = i + m >= n ? i + m - (n - 1) : 0;
            const size_t k1 = std::min (h.size(), i + m + 1);
            for (size_t k = k0; k < k1; ++k)
                sum += h[k] * x[i + m - k];
            out[i] = static_cast<float> (sum);
        }
        x.swap (out);
    }

    /** Playback-head losses for tape at a speed: Wallace spacing loss (54.6 d / lambda dB) and
        gap loss |sin(pi g / lambda) / (pi g / lambda)|, lambda = v / f. Textbook formulas;
        the spacing and gap values are estimates. */
    std::vector<double> headLosses (double speedMetresPerSecond, double spacingMicrons, double gapMicrons, double rate)
    {
        const auto mag = [=] (double f)
        {
            if (f <= 0.0)
                return 1.0;
            const double lambda = speedMetresPerSecond / f * 1e6; // microns
            const double spacingDb = -54.6 * spacingMicrons / lambda;
            const double x = pi * gapMicrons / lambda;
            const double gap = std::abs (std::sin (x) / x);
            return dbToGain (spacingDb) * std::max (gap, 1e-4);
        };
        return firFromMagnitude (mag, rate, 127);
    }

    /** Reads x at a fractional position (cubic Hermite), clamped at the edges. */
    float readAt (const std::vector<float>& x, double pos) noexcept
    {
        const auto len = static_cast<long> (x.size());
        const auto i = static_cast<long> (std::floor (pos));
        const double t = pos - static_cast<double> (i);
        auto at = [&] (long k) { return static_cast<double> (x[static_cast<size_t> (std::clamp (k, 0L, len - 1))]); };
        const double y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return static_cast<float> (((c3 * t + c2) * t + c1) * t + y1);
    }

    /** Speed modulation as a displacement in samples: sinusoids with a given peak speed
        deviation (fraction, 0.001 = 0.1 %) plus a slow random drift. */
    struct SpeedComponent { double hz, deviation; };

    std::vector<double> displacement (size_t n, double rate, std::initializer_list<SpeedComponent> parts, double randomDeviation, Rng& rng)
    {
        std::vector<double> d (n, 0.0);
        for (const auto& p : parts)
        {
            if (p.deviation <= 0.0)
                continue;
            const double amp = p.deviation * rate / (2.0 * pi * p.hz); // samples
            const double phase = rng.uniform() * 2.0 * pi;
            for (size_t i = 0; i < n; ++i)
                d[i] += amp * std::sin (2.0 * pi * p.hz * static_cast<double> (i) / rate + phase);
        }
        if (randomDeviation > 0.0)
        {
            // Random speed: noise low-passed at ~2 Hz, integrated to a displacement.
            auto lp = Biquad::lowpass (2.0, 0.7071, rate);
            std::vector<double> speed (n);
            double rms = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                speed[i] = lp.process (rng.gauss());
                rms += speed[i] * speed[i];
            }
            rms = std::sqrt (rms / static_cast<double> (std::max<size_t> (1, n)));
            if (rms > 0.0)
            {
                double pos = 0.0, mean = 0.0;
                std::vector<double> r (n);
                for (size_t i = 0; i < n; ++i)
                {
                    pos += speed[i] / rms * randomDeviation; // speed deviation x 1 sample per sample
                    pos *= 0.99995;                          // leak: no long-term drift away
                    r[i] = pos;
                    mean += pos;
                }
                mean /= static_cast<double> (n);
                for (size_t i = 0; i < n; ++i)
                    d[i] += r[i] - mean;
            }
        }
        return d;
    }

    void applyDisplacement (std::vector<float>& x, const std::vector<double>& d, double extraDelaySamples = 0.0)
    {
        std::vector<float> out (x.size());
        for (size_t i = 0; i < x.size(); ++i)
            out[i] = readAt (x, static_cast<double> (i) - d[i] - extraDelaySamples);
        x.swap (out);
    }

    double rmsOf (const std::vector<std::vector<float>>& ch)
    {
        double sum = 0.0; size_t n = 0;
        for (const auto& c : ch) { for (const auto v : c) sum += static_cast<double> (v) * v; n += c.size(); }
        return n > 0 ? std::sqrt (sum / static_cast<double> (n)) : 0.0;
    }

    void scaleTo (std::vector<float>& x, double targetRms)
    {
        double sum = 0.0;
        for (const auto v : x) sum += static_cast<double> (v) * v;
        const double rms = x.empty() ? 0.0 : std::sqrt (sum / static_cast<double> (x.size()));
        const double g = rms > 1e-12 ? targetRms / rms : 0.0;
        for (auto& v : x) v = static_cast<float> (v * g);
    }

    struct Ctx
    {
        const MediaDna& dna;
        double rate;
        size_t n;
        int channels;
        Rng rng;
        const std::atomic<bool>* cancel;
        bool cancelled() const { return cancel != nullptr && cancel->load (std::memory_order_relaxed); }
    };

    // ---------------------------------------------------------------- tape (reel and cassette)

    struct TapeSpec
    {
        double speedIps;
        double recordTz, recordTp;      // record pre-emphasis time constants (s)
        double saturation;              // tanh steepness at 0 dB drive
        double bumpHz, bumpDb, lowCutHz;
        double spacingMicrons, gapMicrons;
        double electronicsLpHz;         // 0 = none
        double hissDb;                  // at noise = 1
        double wowDeviation, flutterDeviation, randomDeviation; // at wow = 1
        double wowHz, flutterHz;
        double azimuthMicroseconds;     // right channel offset, at wear = 1
        bool dropouts;
    };

    TapeSpec reelSpec (const MediaDna& d)
    {
        TapeSpec s {};
        const double ips[] = { 7.5, 15.0, 30.0 };
        s.speedIps = ips[std::clamp (d.tapeSpeed, 0, 2)];
        // NAB 50 us at 15 and 7.5 ips, AES 17.5 us at 30 ips (equalisation standards, SOS).
        s.recordTz = s.speedIps >= 30.0 ? 17.5e-6 : 50e-6;
        s.recordTp = s.recordTz / 4.0;            // boost limited to +12 dB (estimate)
        s.saturation = 0.4 + 1.0 * d.character;
        // Head bump rises with speed (estimates: ~35 / 55 / 100 Hz).
        s.bumpHz = s.speedIps < 10.0 ? 35.0 : s.speedIps < 20.0 ? 55.0 : 100.0;
        s.bumpDb = 3.5 * d.character;
        s.lowCutHz = s.bumpHz * 0.35;
        s.spacingMicrons = 0.15 + 0.9 * d.wear;
        s.gapMicrons = 2.5;
        // Slow tape loses top end beyond the head losses (self-erasure, record losses): estimate.
        s.electronicsLpHz = s.speedIps < 10.0 ? 15000.0 : 0.0;
        s.hissDb = -50.0 + (s.speedIps < 10.0 ? 3.0 : s.speedIps > 20.0 ? -3.0 : 0.0);
        // Professional machines: about 0.02 % weighted flutter (Wikipedia, wow and flutter).
        s.wowDeviation = 0.0003; s.flutterDeviation = 0.0002; s.randomDeviation = 0.0002;
        s.wowHz = 0.45; s.flutterHz = 7.0;
        s.azimuthMicroseconds = 4.0;
        s.dropouts = false;
        return s;
    }

    TapeSpec cassetteSpec (const MediaDna& d)
    {
        TapeSpec s {};
        s.speedIps = 1.875;
        s.recordTz = 120e-6;            // Type I playback time constant
        s.recordTp = s.recordTz / 4.0;
        s.saturation = 0.8 + 1.6 * d.character; // less headroom, above all at high frequencies (longer emphasis time constant)
        s.bumpHz = 45.0;
        s.bumpDb = 2.0 * d.character;
        s.lowCutHz = 22.0;
        s.spacingMicrons = 0.25 + 1.2 * d.wear;
        s.gapMicrons = 1.2;
        s.electronicsLpHz = 16000.0 - 4000.0 * d.character;
        s.hissDb = -40.0;
        // Good cassette decks: about 0.08 % weighted (Wikipedia); worn ones much more.
        s.wowDeviation = 0.0015; s.flutterDeviation = 0.0010; s.randomDeviation = 0.0008;
        s.wowHz = 0.8; s.flutterHz = 6.0;
        s.azimuthMicroseconds = 35.0;
        s.dropouts = true;
        return s;
    }

    void dropoutEnvelope (std::vector<double>& gain, double rate, double wear, Rng& rng)
    {
        const double perSecond = 0.6 * wear;
        if (perSecond <= 0.0)
            return;
        double t = 0.0;
        const double seconds = static_cast<double> (gain.size()) / rate;
        while (true)
        {
            t += -std::log (std::max (1e-9, rng.uniform())) / perSecond;
            if (t >= seconds)
                break;
            const double len = 0.015 + 0.1 * rng.uniform();
            const double depth = dbToGain (-(2.0 + 10.0 * wear * rng.uniform()));
            const auto start = static_cast<size_t> (t * rate), count = static_cast<size_t> (len * rate);
            for (size_t i = 0; i < count && start + i < gain.size(); ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (count));
                gain[start + i] *= 1.0 - (1.0 - depth) * w;
            }
        }
    }

    bool renderTape (Ctx& c, std::vector<std::vector<float>>& ch, const TapeSpec& s)
    {
        const auto& d = c.dna;
        const double drive = dbToGain (d.driveDb);
        const double k = s.saturation;
        const double speedMs = s.speedIps * 0.0254;
        const auto losses = headLosses (speedMs, s.spacingMicrons, s.gapMicrons, c.rate);
        const double before = rmsOf (ch);

        // Hiss is recorded on the tape, so it passes the same playback equalisation and losses.
        std::vector<std::vector<float>> hiss (ch.size(), std::vector<float> (c.n, 0.0f));
        const double hissRms = d.noise > 0.0f ? dbToGain (s.hissDb - 30.0 * (1.0 - d.noise)) : 0.0;

        for (size_t chan = 0; chan < ch.size(); ++chan)
        {
            auto& x = ch[chan];
            FirstOrder pre (s.recordTz, s.recordTp, c.rate), post (s.recordTp, s.recordTz, c.rate), hissPost (s.recordTp, s.recordTz, c.rate);
            for (size_t i = 0; i < c.n; ++i)
            {
                // Record: pre-emphasis, then the tape's saturation, then playback de-emphasis.
                // High frequencies hit the saturation hotter, so they compress first.
                const double e = pre.process (drive * x[i]);
                const double sat = std::tanh (k * e) / k;
                x[i] = static_cast<float> (post.process (sat));
                hiss[chan][i] = static_cast<float> (hissPost.process (c.rng.gauss()));
            }
            if (c.cancelled()) return false;

            auto bump = Biquad::peak (s.bumpHz, 1.1, s.bumpDb, c.rate);
            auto cut = Biquad::highpass (s.lowCutHz, 0.7071, c.rate);
            auto lp1 = Biquad::lowpass (s.electronicsLpHz > 0 ? s.electronicsLpHz : 20000.0, 0.5412, c.rate);
            auto lp2 = Biquad::lowpass (s.electronicsLpHz > 0 ? s.electronicsLpHz : 20000.0, 1.3066, c.rate);
            auto hlp1 = lp1, hlp2 = lp2;
            for (size_t i = 0; i < c.n; ++i)
            {
                double y = cut.process (bump.process (x[i]));
                double h = hiss[chan][i];
                if (s.electronicsLpHz > 0.0)
                {
                    y = lp2.process (lp1.process (y));
                    h = hlp2.process (hlp1.process (h));
                }
                x[i] = static_cast<float> (y);
                hiss[chan][i] = static_cast<float> (h);
            }
            convolve (x, losses);
            convolve (hiss[chan], losses);
            if (c.cancelled()) return false;
        }

        // Speed instability (shared by both channels: one tape) and azimuth (right channel late).
        const double w = 2.0 * d.wow;
        auto disp = displacement (c.n, c.rate, { { s.wowHz, s.wowDeviation * w }, { s.flutterHz, s.flutterDeviation * w },
                                                 { s.flutterHz * 2.3, s.flutterDeviation * 0.35 * w } },
                                  s.randomDeviation * w, c.rng);
        for (size_t chan = 0; chan < ch.size(); ++chan)
        {
            const double az = chan == 1 ? s.azimuthMicroseconds * 1e-6 * c.rate * (0.3 + d.wear) : 0.0;
            applyDisplacement (ch[chan], disp, az);
        }
        if (c.cancelled()) return false;

        // Level match, then hiss, then dropouts (tape contact affects everything that is played).
        const double after = rmsOf (ch);
        const double g = d.levelMatch && after > 1e-9 ? std::clamp (before / after, 0.25, 4.0) : 1.0;
        std::vector<double> drop (c.n, 1.0);
        if (s.dropouts)
            dropoutEnvelope (drop, c.rate, d.wear, c.rng);
        for (size_t chan = 0; chan < ch.size(); ++chan)
        {
            if (hissRms > 0.0)
                scaleTo (hiss[chan], hissRms);
            for (size_t i = 0; i < c.n; ++i)
                ch[chan][i] = static_cast<float> ((ch[chan][i] * g + (hissRms > 0.0 ? hiss[chan][i] : 0.0f)) * drop[i]);
        }
        return true;
    }

    // ---------------------------------------------------------------- vinyl

    bool renderVinyl (Ctx& c, std::vector<std::vector<float>>& ch)
    {
        const auto& d = c.dna;
        const double before = rmsOf (ch);
        const double ch01 = d.character;

        // Cut: low frequencies summed to mono (side high-passed), as done to keep the groove trackable.
        if (ch.size() == 2)
        {
            auto hp1 = Biquad::highpass (60.0 + 110.0 * ch01, 0.7071, c.rate);
            for (size_t i = 0; i < c.n; ++i)
            {
                const double m = 0.5 * (ch[0][i] + ch[1][i]);
                const double s = hp1.process (0.5 * (ch[0][i] - ch[1][i]));
                ch[0][i] = static_cast<float> (m + s);
                ch[1][i] = static_cast<float> (m - s);
            }
        }

        const double drive = dbToGain (d.driveDb);
        const double a = 0.04 + 0.12 * ch01;      // tracing distortion: mainly 2nd harmonic
        const double k = 0.5 + 1.0 * ch01;
        for (auto& x : ch)
        {
            auto dc = Biquad::highpass (8.0, 0.7071, c.rate);
            // Moving-magnet cartridge: electrical resonance with the cable capacitance, then roll-off.
            auto res = Biquad::peak (13500.0 - 2500.0 * ch01, 1.8, 1.0 + 3.0 * ch01, c.rate);
            auto roll = Biquad::lowpass (20500.0 - 4500.0 * ch01, 0.7071, c.rate);
            auto warm = Biquad::lowShelf (150.0, 1.5 * ch01, c.rate);
            for (size_t i = 0; i < c.n; ++i)
            {
                const double v = drive * x[i];
                const double traced = std::tanh (k * (v + a * v * v)) / k;
                x[i] = static_cast<float> (warm.process (roll.process (res.process (dc.process (traced)))));
            }
            if (c.cancelled()) return false;
        }

        // Turntable: eccentricity once per revolution at 33 1/3 rpm (0.556 Hz), small flutter.
        const double w = 2.0 * d.wow;
        auto disp = displacement (c.n, c.rate, { { 100.0 / 180.0, 0.0008 * w }, { 2.0 * 100.0 / 180.0, 0.0002 * w }, { 12.0, 0.00008 * w } },
                                  0.0001 * w, c.rng);
        for (auto& x : ch)
            applyDisplacement (x, disp);
        if (c.cancelled()) return false;

        const double after = rmsOf (ch);
        const double g = d.levelMatch && after > 1e-9 ? std::clamp (before / after, 0.25, 4.0) : 1.0;
        for (auto& x : ch)
            for (auto& v : x)
                v = static_cast<float> (v * g);

        // Surface noise (partly correlated between the groove walls) and rumble (mostly vertical,
        // so it appears out of phase between the channels).
        if (d.noise > 0.0f)
        {
            std::vector<float> common (c.n), rumble (c.n);
            std::vector<std::vector<float>> own (ch.size(), std::vector<float> (c.n));
            auto shape = [&] (std::vector<float>& v)
            {
                auto hp = Biquad::highpass (250.0, 0.7071, c.rate);
                auto lp = Biquad::lowpass (9000.0, 0.7071, c.rate);
                for (auto& s : v) s = static_cast<float> (lp.process (hp.process (c.rng.gauss())));
            };
            shape (common);
            for (auto& v : own) shape (v);
            auto rlp = Biquad::lowpass (30.0, 0.7071, c.rate);
            auto arm = Biquad::bandpass (10.0, 2.0, c.rate); // tonearm / cartridge resonance region
            for (auto& s : rumble)
            {
                const double nz = c.rng.gauss();
                s = static_cast<float> (rlp.process (nz) + 2.0 * arm.process (nz));
            }
            const double surface = dbToGain (-66.0 + 24.0 * d.noise);
            const double rumbleRms = dbToGain (-62.0 + 18.0 * d.noise);
            scaleTo (common, surface * 0.7);
            scaleTo (rumble, rumbleRms);
            for (size_t chan = 0; chan < ch.size(); ++chan)
            {
                scaleTo (own[chan], surface * 0.7);
                const float sign = chan == 0 ? 1.0f : -0.8f;
                for (size_t i = 0; i < c.n; ++i)
                    ch[chan][i] += common[i] + own[chan][i] + sign * rumble[i];
            }
        }

        // Crackle (many small ticks) and pops (fewer, louder, repeating once per revolution).
        if (d.wear > 0.0f)
        {
            const double seconds = static_cast<double> (c.n) / c.rate;
            auto addClick = [&] (double t, double level, double hz, double decayMs, double balance)
            {
                const auto start = static_cast<size_t> (t * c.rate);
                const auto len = static_cast<size_t> (decayMs * 6e-3 * c.rate);
                const double decay = std::exp (-1.0 / (decayMs * 1e-3 * c.rate));
                const double w0 = 2.0 * pi * hz / c.rate;
                double env = level;
                for (size_t i = 0; i < len && start + i < c.n; ++i, env *= decay)
                {
                    const double v = env * std::sin (w0 * static_cast<double> (i));
                    ch[0][start + i] += static_cast<float> (v * (1.0 + balance));
                    if (ch.size() > 1)
                        ch[1][start + i] += static_cast<float> (v * (1.0 - balance));
                }
            };
            const double crackleRate = 60.0 * d.wear;
            for (double t = 0.0;;)
            {
                t += -std::log (std::max (1e-9, c.rng.uniform())) / crackleRate;
                if (t >= seconds) break;
                addClick (t, dbToGain (-48.0 + 16.0 * c.rng.uniform()) * (0.5 + d.wear), 2500.0 + 4000.0 * c.rng.uniform(),
                          0.08 + 0.15 * c.rng.uniform(), 0.6 * c.rng.bipolar());
            }
            const double popRate = 0.4 * d.wear;
            const double revolution = 1.8; // 33 1/3 rpm
            for (double t = 0.0;;)
            {
                t += -std::log (std::max (1e-9, c.rng.uniform())) / popRate;
                if (t >= seconds) break;
                const double level = dbToGain (-30.0 + 12.0 * c.rng.uniform()) * (0.5 + d.wear);
                const double hz = 600.0 + 1200.0 * c.rng.uniform(), bal = 0.8 * c.rng.bipolar();
                for (double r = t, l = level; r < seconds && l > level * 0.1; r += revolution, l *= 0.6 + 0.3 * c.rng.uniform())
                    addClick (r, l, hz, 0.4, bal);
            }
        }
        return true;
    }
}

void MediaDna::sanitise() noexcept
{
    if (static_cast<int> (type) > static_cast<int> (MediaType::cassette)) type = MediaType::clean;
    character = clampFinite (character, 0.0f, 1.0f, 0.6f);
    noise = clampFinite (noise, 0.0f, 1.0f, 0.25f);
    driveDb = clampFinite (driveDb, -6.0f, 18.0f, 0.0f);
    wow = clampFinite (wow, 0.0f, 1.0f, 0.5f);
    wear = clampFinite (wear, 0.0f, 1.0f, 0.2f);
    tapeSpeed = std::clamp (tapeSpeed, 0, 2);
}

namespace media
{

Info info (MediaType t) noexcept
{
    switch (t)
    {
        case MediaType::clean:    return { "Clean", "CLEAN HD", "The file as it is, no colouring" };
        case MediaType::vinyl:    return { "Vinyl", "VINYL PRESSING", "Mono bass, groove distortion, cartridge resonance, wow, rumble, surface noise, crackle" };
        case MediaType::reel:     return { "Reel", "REEL-TO-REEL", "Pro tape: saturation that compresses the highs first, head bump, 7.5 / 15 / 30 ips" };
        case MediaType::cassette: return { "Cassette", "CASSETTE TAPE", "1 7/8 ips: early high-frequency saturation, narrow band, hiss, wow and flutter, dropouts" };
    }
    return { "Clean", "CLEAN HD", "" };
}

AudioAssetPtr render (const AudioAsset& source, const MediaDna& dnaIn, AssetId printId, const std::atomic<bool>* cancel)
{
    auto dna = dnaIn;
    dna.sanitise();

    const auto n = static_cast<size_t> (std::max<SamplePosition> (0, source.framesAvailable()));
    const int channels = std::min (2, source.numChannels());
    std::vector<std::vector<float>> ch (static_cast<size_t> (channels));
    for (int c = 0; c < channels; ++c)
        ch[static_cast<size_t> (c)].assign (source.channel (c), source.channel (c) + n);

    // A mono source on vinyl or a stereo tape still plays back mono: channel count is kept.
    Ctx ctx { dna, source.sampleRate(), n, channels, Rng (dna.seed), cancel };
    bool ok = true;
    if (n > 0)
    {
        switch (dna.type)
        {
            case MediaType::clean:    break;
            case MediaType::vinyl:    ok = renderVinyl (ctx, ch); break;
            case MediaType::reel:     ok = renderTape (ctx, ch, reelSpec (dna)); break;
            case MediaType::cassette: ok = renderTape (ctx, ch, cassetteSpec (dna)); break;
        }
    }
    if (! ok)
        return nullptr;

    auto out = std::make_shared<AudioAsset> (printId, channels, static_cast<SamplePosition> (n), source.sampleRate(), source.sourcePath());
    for (int c = 0; c < channels; ++c)
        std::copy (ch[static_cast<size_t> (c)].begin(), ch[static_cast<size_t> (c)].end(), out->writePointer (c));
    out->publishFrames (static_cast<SamplePosition> (n));
    return out;
}

} // namespace media

} // namespace samplex::core
