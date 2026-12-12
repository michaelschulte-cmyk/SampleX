#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "SourceManager.h"
#include "samplex/core/Cue.h"

namespace samplex
{

/** Everything SampleX stores in the host project, as plain data. */
struct ProjectState
{
    std::vector<SourceRef> sources;
    core::CueCollection cues;
    core::AssetId activeSource;
};

/** Versioned, validating (de)serialisation of ProjectState.

    Version history:
      1  empty state (Phase 2)
      2  single "sourcePath" property (Phase 3)
      3  Sources + Cues with stable ids (Phase 4)

    Reading never throws and never trusts the input: unknown versions and malformed
    data produce an empty or partial state, values are range-checked, cues that
    reference unknown sources are dropped. */
namespace StateSerializer
{
    constexpr int currentVersion = 4; // v4: cue playback settings (Phase 5); v3 and v2 are migrated

    juce::ValueTree toValueTree (const ProjectState& state);

    /** Returns nothing if the data is not a SampleX state at all. */
    std::optional<ProjectState> fromValueTree (const juce::ValueTree& tree);

    juce::MemoryBlock toBinary (const ProjectState& state);
    std::optional<ProjectState> fromBinary (const void* data, size_t size);
}

} // namespace samplex
