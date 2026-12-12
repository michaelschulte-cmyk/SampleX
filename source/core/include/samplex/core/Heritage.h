#pragma once

#include "samplex/core/AudioAsset.h"
#include "samplex/core/Cue.h"

#include <algorithm>
#include <cmath>

namespace samplex::core
{

/** Heritage (Phase 10). See Cue.h for the DNA and docs/HERITAGE.md for what is documented
    and what is estimated. Nothing here was measured on hardware. */
namespace heritage
{
    struct ModelInfo
    {
        const char* name;          // shown in the GUI
        const char* inspiredBy;    // "inspired by ..." (nominative reference, not affiliated)
        const char* summary;       // one line: what the model does
    };

    [[nodiscard]] ModelInfo info (HeritageModel) noexcept;

    /** The DNA a model starts from (model field set). custom returns the 1200 values. */
    [[nodiscard]] HeritageDna preset (HeritageModel) noexcept;

    /** Quantises one sample to the DNA's converter (no dither, like the originals). */
    [[nodiscard]] float quantise (float x, int bits, HeritageQuantizer) noexcept;

    /** Record stage, offline (allocates; never on the audio thread). Renders the range of the
        source through drive, record pitch, input filter, resampling to dna.rate and the
        quantiser. Returns a complete asset at dna.rate. framesPerSourceFrame tells how
        source positions map into the print. */
    struct Print
    {
        AudioAssetPtr asset;
        double framesPerSourceFrame = 1.0;
    };
    [[nodiscard]] Print render (const AudioAsset& source, SourceRange range, const HeritageDna&, AssetId printId);

    /** Resonant 2-pole low-pass (TPT state-variable filter), stereo, real-time safe. */
    struct OutputFilter
    {
        float g = 0.0f, k = 1.4142f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        float s1[2] {}, s2[2] {};
        bool active = false;

        void setup (float cutoffHz, float resonance, double sampleRate) noexcept
        {
            active = cutoffHz > 0.0f;
            if (! active)
                return;
            const double fc = std::min (static_cast<double> (cutoffHz), 0.49 * sampleRate);
            g = static_cast<float> (std::tan (3.14159265358979323846 * fc / sampleRate));
            // Damping 1.414 (Butterworth, Q 0.707) at resonance 0 down to 0.1 (Q 10) at 1.
            k = 1.4142f - 1.3142f * std::clamp (resonance, 0.0f, 1.0f);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        float process (int ch, float x) noexcept
        {
            const float v3 = x - s2[ch];
            const float v1 = a1 * s1[ch] + a2 * v3;
            const float v2 = s2[ch] + a2 * s1[ch] + a3 * v3;
            s1[ch] = 2.0f * v1 - s1[ch];
            s2[ch] = 2.0f * v2 - s2[ch];
            return v2;
        }
    };
}

} // namespace samplex::core
