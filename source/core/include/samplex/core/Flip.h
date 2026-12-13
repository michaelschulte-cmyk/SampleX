#pragma once

#include "samplex/core/Analysis.h"
#include "samplex/core/Cue.h"
#include "samplex/core/SourceDna.h"

#include <cstdint>
#include <string>
#include <vector>

namespace samplex::core
{

/** Flip: builds a pad layout from a whole-sample analysis (Phase 12, first stage).
    Rule-based and seeded (same input, settings and seed give the same flip on every
    platform). No trained model is involved; the UI calls it "Flip", not "AI". */
enum class FlipAlgorithm : std::uint8_t
{
    automatic,   // picks a style that fits: drum loops mostly a kit, other samples vary per click
    drumKit,     // kick / snare / hat / perc rows, hats choke each other
    melodicChop, // musical phrases on the beat grid, ranked by level, in time order
    reorder,     // beat slices of the whole sample in a shuffled order (chop & re-order)
    stabs,       // short stabs (1/8 - 1/2 beat) on the strongest hits, some re-pitched
    keyChops,    // one phrase across the pads on the scale of the detected key: play a melody
    stutter,     // micro chops (about 50 - 100 ms) for stutter and fills, mono
    rearrange,   // 1/8-note slices, rearranged, some reversed (break and groove flips)
    pitchedUp,   // phrases pitched up 3 - 7 semitones on tape (sped-up soul)
    pitchedDown, // phrases pitched down 3 - 5 semitones on tape (slowed, darker)
    halfSpeed,   // phrases an octave down on tape: half speed, twice as long
    doubleSpeed, // phrases an octave up on tape: double speed
    shortChops,  // 1/4 - 1/2 beat phrase chops, mono (vocal-style chops; no vocal detection)
    hybrid,      // kicks and snares on pads 1-8, melodic phrases on pads 9-16
};

inline constexpr int numFlipAlgorithms = 14;

/** Vibes: a recipe of techniques, sampling machine and recording medium per musical
    direction. The recipes are SampleX's own rules, informed by public producer guides
    (docs/FLIP_ENGINE.md); they are starting points, not genre detection. */
enum class FlipVibe : std::uint8_t
{
    any, goldenEra, boomBap, darkTrap, neoSoul, rnb, loFi, house, cinematic, experimental
};

inline constexpr int numFlipVibes = 10;

struct FlipVibeInfo
{
    const char* name;
    const char* summary;
    MediaType media;   // suggested recording medium (Source DNA), only applied on request
};

[[nodiscard]] FlipVibeInfo flipVibeInfo (FlipVibe) noexcept;

[[nodiscard]] const char* flipAlgorithmName (FlipAlgorithm) noexcept;

struct FlipSettings
{
    FlipAlgorithm algorithm = FlipAlgorithm::automatic;
    float density = 0.75f;   // 0..1 -> 4..16 pads
    float variation = 0.3f;  // 0..1: pitch/reverse variants, randomness of the choice; above
                             // 0.5 a flip may get one vintage (Heritage) character
    std::uint32_t seed = 1;
    FlipVibe vibe = FlipVibe::any;
    bool preserveKey = false;  // only octave shifts (and the in-key steps of Key chops)
};

struct FlipCue
{
    int pad = 0;             // 0..15, pad 0 = first note (36)
    SourceRange range;
    std::string name;
    CuePlayback playback;    // mode, pitch, reverse, choke; midiNote set by the caller
    int colourIndex = 0;     // into cuePalette
};

struct FlipResult
{
    FlipAlgorithm used = FlipAlgorithm::melodicChop;
    HeritageModel character = HeritageModel::off; // vintage character given to every cue, if any
    std::vector<FlipCue> cues;
    std::string summary;     // one line for the UI, honest about what was found
    FlipVibe vibe = FlipVibe::any;
    MediaType media = MediaType::clean; // the vibe's suggested medium
    std::string title;       // short concept name, e.g. "Boom Bap: Stabs, Heritage 60"
};

[[nodiscard]] FlipResult generateFlip (const AudioAsset&, const SampleAnalysis&, const FlipSettings&);

/** Several distinct flips at once (Flip Studio): each concept uses a different technique of
    the vibe's recipe (and its own seed and machine). A locked concept is passed back
    unchanged in `keep` (same index); the others are regenerated. Reproducible per seed. */
[[nodiscard]] std::vector<FlipResult> generateConcepts (const AudioAsset&, const SampleAnalysis&, const FlipSettings&,
                                                        int count = 4, const std::vector<const FlipResult*>& keep = {});

/** Small portable PRNG (xorshift32), so flips are reproducible across compilers. */
struct FlipRandom
{
    explicit FlipRandom (std::uint32_t seed) noexcept : state (seed == 0 ? 0x9e3779b9u : seed) {}
    std::uint32_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float uniform() noexcept { return static_cast<float> (next() >> 8) / 16777216.0f; } // [0,1)
    int below (int n) noexcept { return n <= 0 ? 0 : static_cast<int> (next() % static_cast<std::uint32_t> (n)); }
    std::uint32_t state;
};

} // namespace samplex::core
