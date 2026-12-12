#pragma once

#include "samplex/core/AudioAsset.h"
#include "samplex/core/SourceRange.h"

#include <vector>

namespace samplex::core
{

/** Whole-sample analysis for Flip (Phase 12). Classic signal processing and rules
    (heuristics), no trained model. Runs off the audio thread; allocates.

    - Hits: onsets (SmartCut) with features from 46 ms after each onset (spectral centroid,
      low/high band energy, flatness, decay) and a rule-based class.
    - Tempo: autocorrelation of the spectral-flux novelty, 70-180 BPM; for loops the BPM is
      snapped so the file holds a whole number of beats when that is within 3 %.
    - Key: chroma over the file and the Krumhansl-Schmuckler key profiles.
    - Drum loop: most hits are kick / snare / hat and the material is noisy, not tonal. */
enum class HitClass : std::uint8_t { kick, snare, hat, perc, tonal };

[[nodiscard]] const char* hitClassName (HitClass) noexcept;

struct Hit
{
    SamplePosition position = 0;
    float strength = 0.0f;         // peak level after the onset, 0..1
    HitClass cls = HitClass::perc;
    bool lowAttack = false;        // new energy below ~150 Hz at the onset
    float centroidHz = 0.0f;       // above 150 Hz (full band for kicks)
    float lowRatio = 0.0f, highRatio = 0.0f, flatness = 0.0f, decayMs = 0.0f, attackMs = 0.0f;
};

struct SampleAnalysis
{
    SourceRange range;
    double sampleRate = 48000.0;
    std::vector<Hit> hits;

    double bpm = 0.0;              // 0 = no tempo found
    float tempoConfidence = 0.0f;  // 0..1
    double beatFrames = 0.0;       // frames per beat (0 without tempo)
    SamplePosition firstBeat = 0;  // first strong hit, used as the grid origin

    bool drumLoop = false;
    float drumConfidence = 0.0f;   // share of kick/snare/hat hits

    int keyRoot = -1;              // 0 = C .. 11 = B, -1 = unknown
    bool minor = false;
    float keyConfidence = 0.0f;    // 0..1 (low on drums)

    [[nodiscard]] int count (HitClass c) const noexcept
    {
        int n = 0;
        for (const auto& h : hits)
            n += h.cls == c ? 1 : 0;
        return n;
    }
};

[[nodiscard]] SampleAnalysis analyseSample (const AudioAsset&, SourceRange range);

/** Classifies one hit from the audio after its onset (exposed for tests). */
[[nodiscard]] Hit classifyHit (const AudioAsset&, SamplePosition onset, SamplePosition nextOnset);

[[nodiscard]] const char* keyName (int root, bool minor) noexcept;

} // namespace samplex::core
