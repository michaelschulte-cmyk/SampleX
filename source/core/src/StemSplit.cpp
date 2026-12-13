#include "samplex/core/StemSplit.h"

#include "samplex/core/Fft.h"

#include <algorithm>
#include <cmath>

namespace samplex::core::stems
{

namespace
{
    double sinc (double x) { return std::abs (x) < 1e-12 ? 1.0 : std::sin (fftPi * x) / (fftPi * x); }

    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }
}

std::vector<float> resample (const float* in, std::size_t length, double fromRate, double toRate)
{
    if (length == 0 || fromRate <= 0.0 || toRate <= 0.0)
        return {};
    if (std::abs (fromRate - toRate) < 1e-9)
        return std::vector<float> (in, in + length);

    const double ratio = toRate / fromRate;
    const double cutoff = std::min (1.0, ratio) * 0.97; // low-pass below the lower Nyquist
    constexpr int half = 32;
    const double beta = 8.0, i0beta = besselI0 (beta);
    const auto outLength = static_cast<std::size_t> (std::llround (static_cast<double> (length) * ratio));
    std::vector<float> out (outLength);
    const double scale = 1.0 / cutoff;

    for (std::size_t n = 0; n < outLength; ++n)
    {
        const double pos = static_cast<double> (n) / ratio;
        const auto centre = static_cast<long long> (std::floor (pos));
        double acc = 0.0, wsum = 0.0;
        for (long long k = centre - static_cast<long long> (half * scale); k <= centre + static_cast<long long> (half * scale) + 1; ++k)
        {
            const double d = (pos - static_cast<double> (k)) * cutoff;
            if (std::abs (d) >= half)
                continue;
            const double r = d / half;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0beta * sinc (d);
            wsum += w;
            if (k >= 0 && static_cast<std::size_t> (k) < length)
                acc += w * in[k];
        }
        out[n] = static_cast<float> (wsum > 0.0 ? acc / wsum : 0.0);
    }
    return out;
}

SpectralMaskSeparator::SpectralMaskSeparator (std::string name, std::vector<std::string> stemNames,
                                              std::unique_ptr<MaskNetwork> net, SpectralSettings s)
    : modelName (std::move (name)), names (std::move (stemNames)), network (std::move (net)), settings (s)
{
}

Result SpectralMaskSeparator::separate (const AudioAsset& input, AssetId firstId, const Progress& progress)
{
    Result result;
    result.names = names;
    const auto length = input.framesAvailable();
    const int channelsIn = input.numChannels();
    const int stemsCount = network != nullptr ? network->numStems() : 0;
    if (length <= 0 || channelsIn <= 0 || stemsCount != static_cast<int> (names.size()))
    {
        result.error = "nothing to separate";
        return result;
    }

    const int N = settings.fftSize, H = settings.hop, T = settings.frames;
    const int fullBins = N / 2 + 1;
    const int F = std::clamp (settings.bins, 1, fullBins);

    // The network wants stereo at its rate: mono is duplicated.
    std::vector<std::vector<float>> mix (2);
    for (int c = 0; c < 2; ++c)
    {
        const auto* src = input.channel (std::min (c, channelsIn - 1));
        mix[static_cast<size_t> (c)] = resample (src, static_cast<std::size_t> (length), input.sampleRate(), settings.sampleRate);
    }
    const auto len = mix[0].size();
    if (! progress (0.02f))
    {
        result.error = "cancelled";
        return result;
    }

    // STFT as Spleeter: one frame of zeros in front, padded at the end.
    std::vector<float> window (static_cast<size_t> (N));
    for (int i = 0; i < N; ++i)
        window[static_cast<size_t> (i)] = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * fftPi * i / N));
    const auto padded = len + static_cast<size_t> (N);
    const int frameCount = static_cast<int> ((padded + static_cast<size_t> (H) - 1) / static_cast<size_t> (H));
    const Fft fft (static_cast<size_t> (N));

    // spec[c][frame][bin] (re, im)
    std::vector<std::vector<float>> re (2, std::vector<float> (static_cast<size_t> (frameCount) * static_cast<size_t> (fullBins)));
    auto im = re;
    {
        std::vector<float> fr (static_cast<size_t> (N)), fi (static_cast<size_t> (N));
        for (int c = 0; c < 2; ++c)
            for (int f = 0; f < frameCount; ++f)
            {
                for (int i = 0; i < N; ++i)
                {
                    const long long p = static_cast<long long> (f) * H + i - N; // minus the zero frame
                    const float x = p >= 0 && static_cast<size_t> (p) < len ? mix[static_cast<size_t> (c)][static_cast<size_t> (p)] : 0.0f;
                    fr[static_cast<size_t> (i)] = x * window[static_cast<size_t> (i)];
                    fi[static_cast<size_t> (i)] = 0.0f;
                }
                fft.perform (fr, fi);
                const auto base = static_cast<size_t> (f) * static_cast<size_t> (fullBins);
                std::copy (fr.begin(), fr.begin() + fullBins, re[static_cast<size_t> (c)].begin() + static_cast<long> (base));
                std::copy (fi.begin(), fi.begin() + fullBins, im[static_cast<size_t> (c)].begin() + static_cast<long> (base));
            }
    }
    if (! progress (0.08f))
    {
        result.error = "cancelled";
        return result;
    }

    // Masks per segment of T frames (the last one zero-padded), one network call per segment.
    const int segments = (frameCount + T - 1) / T;
    std::vector<std::vector<float>> masks (static_cast<size_t> (stemsCount),
                                           std::vector<float> (static_cast<size_t> (frameCount) * static_cast<size_t> (F) * 2));
    std::vector<float> in (static_cast<size_t> (2 * T * F));
    std::vector<std::vector<float>> est;
    for (int s = 0; s < segments; ++s)
    {
        std::fill (in.begin(), in.end(), 0.0f);
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < T; ++t)
            {
                const int f = s * T + t;
                if (f >= frameCount)
                    break;
                const auto base = static_cast<size_t> (f) * static_cast<size_t> (fullBins);
                for (int b = 0; b < F; ++b)
                {
                    const float a = re[static_cast<size_t> (c)][base + static_cast<size_t> (b)];
                    const float bI = im[static_cast<size_t> (c)][base + static_cast<size_t> (b)];
                    in[(static_cast<size_t> (c) * static_cast<size_t> (T) + static_cast<size_t> (t)) * static_cast<size_t> (F) + static_cast<size_t> (b)] = std::sqrt (a * a + bI * bI);
                }
            }

        if (! network->run (in, 1, T, F, est) || static_cast<int> (est.size()) != stemsCount)
        {
            result.error = "model failed: " + network->error();
            return result;
        }

        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < T; ++t)
            {
                const int f = s * T + t;
                if (f >= frameCount)
                    break;
                for (int b = 0; b < F; ++b)
                {
                    const auto idx = (static_cast<size_t> (c) * static_cast<size_t> (T) + static_cast<size_t> (t)) * static_cast<size_t> (F) + static_cast<size_t> (b);
                    double sum = 1e-10;
                    for (int k = 0; k < stemsCount; ++k)
                        sum += std::pow (static_cast<double> (est[static_cast<size_t> (k)][idx]), static_cast<double> (settings.exponent));
                    for (int k = 0; k < stemsCount; ++k)
                    {
                        const double e = std::pow (static_cast<double> (est[static_cast<size_t> (k)][idx]), static_cast<double> (settings.exponent));
                        masks[static_cast<size_t> (k)][(static_cast<size_t> (f) * static_cast<size_t> (F) + static_cast<size_t> (b)) * 2 + static_cast<size_t> (c)]
                            = static_cast<float> ((e + 1e-10 / stemsCount) / sum);
                    }
                }
            }

        if (! progress (0.08f + 0.8f * static_cast<float> (s + 1) / static_cast<float> (segments)))
        {
            result.error = "cancelled";
            return result;
        }
    }

    // Inverse STFT per stem (window, overlap-add, Spleeter's 2/3 compensation), back to the input rate.
    std::vector<float> fr (static_cast<size_t> (N)), fi (static_cast<size_t> (N));
    for (int k = 0; k < stemsCount; ++k)
    {
        auto asset = std::make_shared<AudioAsset> (AssetId { firstId.value + static_cast<std::uint64_t> (k) }, channelsIn, length, input.sampleRate(), std::string {});
        for (int c = 0; c < 2; ++c)
        {
            if (c >= channelsIn && channelsIn == 1)
                break;
            std::vector<float> out (static_cast<size_t> (frameCount) * static_cast<size_t> (H) + static_cast<size_t> (N), 0.0f);
            for (int f = 0; f < frameCount; ++f)
            {
                const auto base = static_cast<size_t> (f) * static_cast<size_t> (fullBins);
                for (int b = 0; b < fullBins; ++b)
                {
                    const float m = b < F ? masks[static_cast<size_t> (k)][(static_cast<size_t> (f) * static_cast<size_t> (F) + static_cast<size_t> (b)) * 2 + static_cast<size_t> (c)] : 0.0f;
                    fr[static_cast<size_t> (b)] = m * re[static_cast<size_t> (c)][base + static_cast<size_t> (b)];
                    fi[static_cast<size_t> (b)] = -m * im[static_cast<size_t> (c)][base + static_cast<size_t> (b)]; // conjugate: inverse via forward FFT
                }
                for (int b = fullBins; b < N; ++b) // Hermitian half (already conjugated)
                {
                    fr[static_cast<size_t> (b)] = fr[static_cast<size_t> (N - b)];
                    fi[static_cast<size_t> (b)] = -fi[static_cast<size_t> (N - b)];
                }
                fft.perform (fr, fi);
                const auto start = static_cast<size_t> (f) * static_cast<size_t> (H);
                for (int i = 0; i < N; ++i)
                    out[start + static_cast<size_t> (i)] += fr[static_cast<size_t> (i)] / static_cast<float> (N) * window[static_cast<size_t> (i)];
            }
            std::vector<float> stem (out.begin() + N, out.begin() + N + static_cast<long> (len));
            for (auto& x : stem)
                x *= 2.0f / 3.0f;
            const auto back = resample (stem.data(), stem.size(), settings.sampleRate, input.sampleRate());
            auto* dst = asset->writePointer (c);
            for (SamplePosition i = 0; i < length; ++i)
                dst[i] = static_cast<size_t> (i) < back.size() ? back[static_cast<size_t> (i)] : 0.0f;
        }
        if (channelsIn > 2)
            for (int c = 2; c < channelsIn; ++c)
                std::copy (asset->channel (1), asset->channel (1) + length, asset->writePointer (c));
        asset->publishFrames (length);
        result.stems.push_back (std::move (asset));
        if (! progress (0.88f + 0.12f * static_cast<float> (k + 1) / static_cast<float> (stemsCount)))
        {
            result.error = "cancelled";
            result.stems.clear();
            return result;
        }
    }
    return result;
}

} // namespace samplex::core::stems
