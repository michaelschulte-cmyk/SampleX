#pragma once

#include "samplex/core/AudioAsset.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace samplex::core::stems
{

/** Stem separation, offline and never on the audio thread.

    Two layers, so the model can be exchanged later (a licensed or own model):
    - Separator: audio in, named stems out. Any model family fits behind it (spectral masks
      like Spleeter, waveform models like Demucs).
    - MaskNetwork: the trained network of a spectral-mask separator (magnitudes in,
      estimated stem magnitudes out). The plugin provides one that runs an ONNX model.

    SpectralMaskSeparator is Spleeter's pipeline (Deezer, MIT): STFT 4096/1024 with a periodic
    Hann window, 512-frame segments, the network's estimates turned into ratio masks
    (exponent 2) applied to the complex STFT, bins above F muted, inverse STFT. Verified
    against the reference Python implementation (tools/stems/README.md). */

struct Progress
{
    /** Called with 0..1. Return false to cancel. */
    std::function<bool (float)> report;
    [[nodiscard]] bool operator() (float p) const { return ! report || report (p); }
};

struct Result
{
    std::vector<std::string> names;      // e.g. vocals, drums, bass, other
    std::vector<AudioAssetPtr> stems;    // same rate, length and channel count as the input
    std::string error;                   // empty on success; "cancelled" when stopped
    [[nodiscard]] bool ok() const noexcept { return error.empty() && ! stems.empty(); }
};

class Separator
{
public:
    virtual ~Separator() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::vector<std::string> stemNames() const = 0;
    /** Ids for the new assets are firstId, firstId + 1, ... */
    [[nodiscard]] virtual Result separate (const AudioAsset& input, AssetId firstId, const Progress& progress) = 0;
};

class MaskNetwork
{
public:
    virtual ~MaskNetwork() = default;
    [[nodiscard]] virtual int numStems() const = 0;
    /** input: [batch][2][frames][bins] magnitudes. outputs: one buffer per stem, same layout,
        resized by the network. Returns false (with error()) on failure. */
    virtual bool run (const std::vector<float>& input, int batch, int frames, int bins,
                      std::vector<std::vector<float>>& outputs) = 0;
    [[nodiscard]] virtual std::string error() const { return {}; }
};

struct SpectralSettings
{
    double sampleRate = 44100.0; // the network's rate; other inputs are resampled
    int fftSize = 4096;
    int hop = 1024;
    int frames = 512;            // T, frames per network segment
    int bins = 1536;             // F, bins given to the network (1536 = up to 16.5 kHz)
    float exponent = 2.0f;
};

class SpectralMaskSeparator final : public Separator
{
public:
    SpectralMaskSeparator (std::string name, std::vector<std::string> stemNames,
                           std::unique_ptr<MaskNetwork> network, SpectralSettings settings = {});

    [[nodiscard]] std::string name() const override { return modelName; }
    [[nodiscard]] std::vector<std::string> stemNames() const override { return names; }
    [[nodiscard]] Result separate (const AudioAsset& input, AssetId firstId, const Progress& progress) override;

private:
    std::string modelName;
    std::vector<std::string> names;
    std::unique_ptr<MaskNetwork> network;
    SpectralSettings settings;
};

/** Windowed-sinc resampling (offline, 64 taps, Kaiser-like window). For the model's rate. */
[[nodiscard]] std::vector<float> resample (const float* in, std::size_t length, double fromRate, double toRate);

} // namespace samplex::core::stems
