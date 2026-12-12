#pragma once

#include "samplex/core/SourceRange.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace samplex::core
{

/** Stable cue identifier. Never reused within an instrument, survives save/load. */
struct CueId
{
    std::uint64_t value = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept { return value != 0; }
    friend constexpr bool operator== (CueId, CueId) = default;
};

/** Identifier of an immutable source audio asset. */
struct AssetId
{
    std::uint64_t value = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept { return value != 0; }
    friend constexpr bool operator== (AssetId, AssetId) = default;
};

/** A cue is an independent playable region of a source asset.
    It is not a marker between two slices: cues may overlap, share start positions
    or reference identical regions with different settings. */
struct Cue
{
    CueId id;
    AssetId source;
    SourceRange range;
    std::string name;
    std::uint32_t colourArgb = 0xffd78148; // cue.orange from the design system
    bool locked = false;
};

/** Owns the cues of one instrument. Message-thread only; the audio thread receives
    immutable snapshots (introduced in Phase 4/5). */
class CueCollection
{
public:
    /** Creates a cue. Returns nothing if the range is invalid for the given source length. */
    std::optional<CueId> addCue (AssetId source, SamplePosition start, SamplePosition end,
                                 SamplePosition sourceLength, std::string name = {});

    bool removeCue (CueId id);

    /** Changes only the given cue. Neighbouring or overlapping cues are never modified.
        Fails for locked cues and invalid ranges. */
    bool setRange (CueId id, SamplePosition start, SamplePosition end, SamplePosition sourceLength);

    bool setLocked (CueId id, bool locked);

    [[nodiscard]] const Cue* find (CueId id) const noexcept;
    [[nodiscard]] const std::vector<Cue>& cues() const noexcept { return cueList; }
    [[nodiscard]] std::size_t size() const noexcept { return cueList.size(); }

    /** All cues whose range contains the given source position (overlaps allowed). */
    [[nodiscard]] std::vector<CueId> cuesAt (SamplePosition pos) const;

private:
    Cue* findMutable (CueId id) noexcept;

    std::vector<Cue> cueList;
    std::uint64_t nextId = 1;
};

} // namespace samplex::core
