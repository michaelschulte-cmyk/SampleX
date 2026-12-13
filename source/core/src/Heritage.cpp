#include "samplex/core/Heritage.h"

#include <algorithm>
#include <array>
#include <vector>

namespace samplex::core::heritage
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    double besselI0 (double x)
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

    /** Offline band-limiting resampler for the "ideal" input filter: Kaiser-windowed sinc
        (beta 9, about -90 dB stopband), passband to 95 % of the machine Nyquist, stopband from
        the machine Nyquist. Long kernel, tabulated once per render. */
    struct IdealResampler
    {
        IdealResampler (double ratioIn) : ratio (std::max (1.0, ratioIn))
        {
            // Normalised to the slower of the two rates: cutoff/stop in cycles per input sample.
            fc = 0.5 * 0.975 / ratio;                         // transition centred at 97.5 % of the target Nyquist
            const double transition = 0.5 * 0.05 / ratio;     // 95 % .. 100 %
            constexpr double attenuation = 90.0, beta = 9.0;
            const double taps = (attenuation - 8.0) / (2.285 * 2.0 * pi * transition);
            half = static_cast<int> (std::ceil (taps / 2.0)) + 1;
            table.resize (static_cast<size_t> (half * resolution + 2));
            const double i0b = besselI0 (beta);
            for (size_t i = 0; i < table.size(); ++i)
            {
                const double x = static_cast<double> (i) / resolution;     // input samples from the centre
                const double t = x / half;
                const double w = t < 1.0 ? besselI0 (beta * std::sqrt (1.0 - t * t)) / i0b : 0.0;
                const double arg = 2.0 * pi * fc * x;
                const double sinc = x == 0.0 ? 1.0 : std::sin (arg) / arg;
                table[i] = 2.0 * fc * sinc * w;
            }
        }

        float read (const std::vector<float>& data, double pos) const
        {
            const auto n = static_cast<SamplePosition> (std::floor (pos));
            const double frac = pos - static_cast<double> (n);
            const auto len = static_cast<SamplePosition> (data.size());
            double sum = 0.0;
            for (int k = -half + 1; k <= half; ++k)
            {
                const auto idx = n + k;
                if (idx < 0 || idx >= len)
                    continue;
                const double x = std::abs (static_cast<double> (k) - frac) * resolution;
                const auto i = static_cast<size_t> (x);
                if (i + 1 >= table.size())
                    continue;
                const double f = x - static_cast<double> (i);
                sum += static_cast<double> (data[static_cast<size_t> (idx)]) * (table[i] + f * (table[i + 1] - table[i]));
            }
            return static_cast<float> (sum);
        }

        static constexpr int resolution = 256;
        double ratio, fc = 0.5;
        int half = 8;
        std::vector<double> table;
    };

    /** Biquad low-pass (RBJ), used for the Butterworth input filter. */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        void lowpass (double fc, double q, double rate)
        {
            const double w = 2.0 * pi * fc / rate, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            b0 = (1.0 - c) / 2.0 / a0;
            b1 = (1.0 - c) / a0;
            b2 = b0;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - alpha) / a0;
        }

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
}

ModelInfo info (HeritageModel m) noexcept
{
    switch (m)
    {
        case HeritageModel::off:    return { "Off", "", "Clean playback" };
        case HeritageModel::h60:    return { "Heritage 60", "inspired by the Akai MPC60",
                                             "40 kHz, 12 bit companded, warm drive, soft top (estimates)" };
        case HeritageModel::h950:   return { "Heritage 950", "inspired by the Akai S950",
                                             "22.05 kHz, 12 bit, steep filters, dark resonant low-pass (estimates)" };
        case HeritageModel::h1200:  return { "Heritage 1200", "inspired by the E-mu SP-1200",
                                             "26.04 kHz, 12 bit, no anti-alias, drop-sample pitch, hot input" };
        case HeritageModel::h3000:  return { "Heritage 3000", "inspired by the Akai MPC3000",
                                             "44.1 kHz, 16 bit, the cleanest, gentle resonant low-pass" };
        case HeritageModel::custom: return { "Custom DNA", "", "Your own converter settings" };
    }
    return { "Off", "", "" };
}

HeritageDna preset (HeritageModel m) noexcept
{
    HeritageDna d;
    d.model = m;

    switch (m)
    {
        case HeritageModel::off:
            break;
        // Rates, bit depths and the companded 60 converter are from public sources (see
        // docs/HERITAGE_RESEARCH.md). Drive, filter cutoffs and resonance are our estimates,
        // chosen so that the four machines are clearly different: hot input saturation before
        // the converter, the input anti-alias choice and the output filter are what public
        // guides name as the audible character of these samplers. Not measured on hardware.
        case HeritageModel::h60:
            d.rate = 40000.0;                                  // documented
            d.bits = 12;
            d.quantizer = HeritageQuantizer::nonlinear;        // documented as nonlinear; curve = hypothesis
            d.inputFilter = HeritageInputFilter::ideal;        // estimate
            d.dac = HeritageDac::reconstruct;                  // estimate
            d.driveDb = 6.0f;                                  // estimate: warm, punchy input stage
            d.outputFilterHz = 15000.0f;                       // estimate (documented ~18 kHz response, analog stage softer)
            d.outputResonance = 0.05f;
            break;
        case HeritageModel::h950:
            d.rate = 22050.0;                                  // our default; the original is variable 7.5 to 48 kHz,
                                                               // lower rates were common to save memory (estimate)
            d.bits = 12;
            d.inputFilter = HeritageInputFilter::butterworth;  // per an emulation vendor, not a primary source
            d.dac = HeritageDac::reconstruct;
            d.driveDb = 3.0f;                                  // estimate
            d.outputFilterHz = 8500.0f;                        // estimate: the low-pass users single out as its sound
            d.outputResonance = 0.2f;                         // estimate
            break;
        case HeritageModel::h1200:
        case HeritageModel::custom:
            d.rate = 26040.0;                                  // secondary sources
            d.bits = 12;
            d.inputFilter = HeritageInputFilter::none;         // estimate: no anti-alias, the gritty end of the range
            d.dac = HeritageDac::dropSample;                   // secondary sources and press
            d.driveDb = 12.0f;                                 // estimate: hot input, as commonly used, as commonly used
            d.outputFilterHz = 0.0f;                           // like the unfiltered outputs
            break;
        case HeritageModel::h3000:
            d.rate = 44100.0;                                  // documented
            d.bits = 16;
            d.inputFilter = HeritageInputFilter::ideal;
            d.dac = HeritageDac::reconstruct;
            d.driveDb = 0.0f;                                  // the cleanest of the four
            d.outputFilterHz = 17000.0f;                       // estimate (a resonant LPF exists per voice)
            d.outputResonance = 0.2f;
            break;
    }

    return d;
}

float quantise (float x, int bits, HeritageQuantizer q) noexcept
{
    x = std::clamp (x, -1.0f, 1.0f);
    const int b = std::clamp (bits, 4, 24);

    if (q == HeritageQuantizer::linear)
    {
        const float steps = static_cast<float> (1 << (b - 1));
        return std::clamp (std::round (x * steps), -steps, steps - 1.0f) / steps;
    }

    // Companded hypothesis: mu-law (mu 255) with the given code width. Small signals get finer
    // steps than linear, loud ones coarser. Not measured on hardware.
    constexpr float mu = 255.0f;
    const float sign = x < 0.0f ? -1.0f : 1.0f;
    const float y = std::log1p (mu * std::abs (x)) / std::log1p (mu);
    const float steps = static_cast<float> ((1 << (b - 1)) - 1);
    const float yq = std::round (y * steps) / steps;
    return sign * (std::expm1 (yq * std::log1p (mu)) / mu);
}

Print render (const AudioAsset& source, SourceRange range, const HeritageDna& dnaIn, AssetId printId)
{
    auto dna = dnaIn;
    dna.sanitise();
    range.start = std::clamp<SamplePosition> (range.start, 0, source.framesAvailable());
    range.end = std::clamp<SamplePosition> (range.end, range.start, source.framesAvailable());

    const double srcRate = source.sampleRate();
    const double speed = std::pow (2.0, static_cast<double> (dna.recordSemitones) / 12.0); // > 1: played faster into the sampler
    const double ratio = srcRate * speed / dna.rate;  // source frames per print frame
    const auto length = std::max<SamplePosition> (1, static_cast<SamplePosition> (std::ceil (static_cast<double> (range.length()) / ratio)));
    const int channels = std::min (2, source.numChannels());

    auto print = std::make_shared<AudioAsset> (printId, channels, length, dna.rate, std::string {});
    const float drive = dna.driveDb > 0.0f ? std::pow (10.0f, dna.driveDb / 20.0f) : 1.0f;

    std::vector<float> stage (static_cast<size_t> (range.length()));
    const IdealResampler ideal (ratio);

    for (int ch = 0; ch < channels; ++ch)
    {
        const float* in = source.channel (ch) + range.start;

        // Input stage: soft saturation (estimate of an analogue input driven hot). Divided by the
        // drive so that switching models does not change the level of quiet material: only the
        // peaks get squashed, which is what the drive is for.
        for (size_t i = 0; i < stage.size(); ++i)
            stage[i] = dna.driveDb > 0.0f ? std::tanh (drive * in[i]) / drive : in[i]; // unity gain for quiet signals

        // Input filter at the source rate (Butterworth: 6th order at 0.45 x machine rate).
        if (dna.inputFilter == HeritageInputFilter::butterworth)
        {
            const double fc = std::min (0.45 * dna.rate / speed, 0.49 * srcRate);
            std::array<Biquad, 3> sections;
            const double qs[] = { 0.5176, 0.7071, 1.9319 };
            for (size_t s = 0; s < 3; ++s)
                sections[s].lowpass (fc, qs[s], srcRate);
            for (auto& v : stage)
            {
                double y = v;
                for (auto& s : sections)
                    y = s.process (y);
                v = static_cast<float> (y);
            }
        }

        float* out = print->writePointer (ch);
        const auto len = static_cast<SamplePosition> (stage.size());

        for (SamplePosition i = 0; i < length; ++i)
        {
            const double pos = static_cast<double> (i) * ratio;
            float x = 0.0f;

            switch (dna.inputFilter)
            {
                case HeritageInputFilter::ideal:
                    x = ideal.read (stage, pos); // band-limits to the machine Nyquist
                    break;
                case HeritageInputFilter::butterworth:
                {
                    const auto n = static_cast<SamplePosition> (pos);
                    const auto f = static_cast<float> (pos - static_cast<double> (n));
                    const float a = n < len ? stage[static_cast<size_t> (n)] : 0.0f;
                    const float b = n + 1 < len ? stage[static_cast<size_t> (n + 1)] : 0.0f;
                    x = a + f * (b - a);
                    break;
                }
                case HeritageInputFilter::none:
                {
                    const auto n = static_cast<SamplePosition> (pos); // plain decimation: aliasing on purpose
                    x = n < len ? stage[static_cast<size_t> (n)] : 0.0f;
                    break;
                }
            }

            out[i] = quantise (x, dna.bits, dna.quantizer);
        }
    }

    print->publishFrames (length);
    return { print, 1.0 / ratio };
}

} // namespace samplex::core::heritage
