#pragma once

#include <cstdint>
#include <optional>

namespace samplex::core
{

/** Position in the source audio, in source sample frames (never in output samples). */
using SamplePosition = std::int64_t;

/** Half-open range [start, end) in source sample coordinates. */
struct SourceRange
{
    SamplePosition start = 0;
    SamplePosition end   = 0;

    [[nodiscard]] constexpr SamplePosition length() const noexcept { return end - start; }
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return end <= start; }

    [[nodiscard]] constexpr bool overlaps (const SourceRange& other) const noexcept
    {
        return start < other.end && other.start < end;
    }

    [[nodiscard]] constexpr bool contains (SamplePosition pos) const noexcept
    {
        return pos >= start && pos < end;
    }

    friend constexpr bool operator== (const SourceRange&, const SourceRange&) = default;
};

/** Returns a valid range inside [0, sourceLength), or nothing if no non-empty range is possible.
    Used to reject negative, inverted or out-of-range positions coming from the UI, MIDI or state. */
[[nodiscard]] std::optional<SourceRange> makeValidRange (SamplePosition start,
                                                         SamplePosition end,
                                                         SamplePosition sourceLength) noexcept;

/** Moves a range by delta while keeping its length, clamped to the source bounds. */
[[nodiscard]] SourceRange moveClamped (SourceRange range, SamplePosition delta, SamplePosition sourceLength) noexcept;

} // namespace samplex::core
