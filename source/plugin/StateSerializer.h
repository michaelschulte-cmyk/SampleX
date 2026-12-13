#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "SourceManager.h"
#include "samplex/core/Cue.h"
#include "samplex/core/VoiceEngine.h"
#include "samplex/core/SourceDna.h"

namespace samplex
{

/** Everything SampleX stores in the host project, as plain data. */
struct ProjectState
{
    std::vector<SourceRef> sources;
    core::CueCollection cues;
    core::AssetId activeSource;

    // Keyboard and mapping settings (v4, Phase 6; absent in older v4 data = defaults).
    core::KeyMode keyMode = core::KeyMode::slice;
    core::CueId chromaticCue;
    bool layerOnCollision = false; // false: mapping a used note takes it from the other cue
    float outputDb = 0.0f;         // output parameter (Phase 7)
    float globalPitch = 0.0f;      // semitones, whole instrument (v5)
    float globalFine = 0.0f;       // cents (v5)
    float fxTape = 0.0f, fxCrush = 0.0f, fxFilter = 0.0f, fxSpace = 0.0f; // master effects (v5)
    core::MediaDna media;          // Source DNA (v5, optional child; absent = Clean)
};

/** Versioned, validating (de)serialisation of ProjectState.

    Version history:
      1  empty state (Phase 2)
      2  single "sourcePath" property (Phase 3)
      3  Sources + Cues with stable ids (Phase 4)
      4  cue playback settings (Phase 5), key mode / chromatic cue / collision rule (Phase 6)

    Reading never throws and never trusts the input: unknown versions and malformed
    data produce an empty or partial state, values are range-checked, cues that
    reference unknown sources are dropped. */
namespace StateSerializer
{
    constexpr int currentVersion = 5; // v5: Heritage DNA per cue (Phase 10); v4: cue playback (Phase 5); v4, v3 and v2 are migrated

    juce::ValueTree toValueTree (const ProjectState& state);

    /** Returns nothing if the data is not a SampleX state at all. */
    std::optional<ProjectState> fromValueTree (const juce::ValueTree& tree);

    juce::MemoryBlock toBinary (const ProjectState& state);
    std::optional<ProjectState> fromBinary (const void* data, size_t size);
}

} // namespace samplex
