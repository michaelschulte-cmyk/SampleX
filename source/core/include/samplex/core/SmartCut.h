#pragma once

#include "samplex/core/AudioAsset.h"
#include "samplex/core/SourceRange.h"

#include <vector>

namespace samplex::core
{

/** SmartCut (Phase 9): finds cut points in audio. Runs on a background or message thread,
    never on the audio thread (it allocates).

    Onsets: spectral flux (log magnitude, half-wave rectified) on a 1024-point STFT with a
    256-sample hop, adaptive threshold (local median + offset set by sensitivity), peak
    picking with a minimum gap, then refinement to the sample: the cut is moved back to just
    before the energy rise and optionally to the nearest zero crossing. */
struct SmartCutSettings
{
    float sensitivity = 0.5f;    // 0 = only strong hits, 1 = many cuts
    double minGapMs = 60.0;      // minimum distance between cuts
    bool snapToZeroCrossing = true;
    double zeroCrossingWindowMs = 1.0;
};

class SmartCut
{
public:
    /** Onset positions (source frames) inside the range, sorted. The range start is not included
        unless an onset is detected there. */
    static std::vector<SamplePosition> findOnsets (const AudioAsset& asset, SourceRange range, const SmartCutSettings& settings);

    /** Spectral-flux novelty of the range, normalised to 0..1; value k belongs to the frame
        centred at range.start + k * noveltyHop. Used by onset detection and the analysis. */
    static constexpr int noveltyHop = 256;
    static std::vector<float> novelty (const AudioAsset& asset, SourceRange range);

    /** Equal slices: n - 1 inner cut points, exact to the sample. */
    static std::vector<SamplePosition> equalCuts (SourceRange range, int slices);

    /** Cut points every `beats` beats at the given tempo, starting at range.start. */
    static std::vector<SamplePosition> beatCuts (SourceRange range, double sampleRate, double bpm, double beats);

    /** Nearest zero crossing (sign change of the mono mix) within ±window frames, else pos. */
    static SamplePosition snapToZeroCrossing (const AudioAsset& asset, SamplePosition pos, SamplePosition window);

    /** Turns cut points into consecutive ranges covering [range.start, range.end). Cuts closer
        than minLength to a neighbour are dropped. */
    static std::vector<SourceRange> cutsToRanges (SourceRange range, std::vector<SamplePosition> cuts, SamplePosition minLength = 64);
};

} // namespace samplex::core
