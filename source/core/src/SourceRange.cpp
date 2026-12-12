#include "samplex/core/SourceRange.h"

#include <algorithm>

namespace samplex::core
{

std::optional<SourceRange> makeValidRange (SamplePosition start, SamplePosition end, SamplePosition sourceLength) noexcept
{
    if (sourceLength <= 0)
        return std::nullopt;

    if (end < start)
        std::swap (start, end);

    start = std::clamp<SamplePosition> (start, 0, sourceLength);
    end   = std::clamp<SamplePosition> (end, 0, sourceLength);

    if (end <= start)
        return std::nullopt;

    return SourceRange { start, end };
}

SourceRange moveClamped (SourceRange range, SamplePosition delta, SamplePosition sourceLength) noexcept
{
    const auto len = std::min (range.length(), sourceLength);
    auto newStart = std::clamp<SamplePosition> (range.start + delta, 0, std::max<SamplePosition> (0, sourceLength - len));
    return { newStart, newStart + len };
}

} // namespace samplex::core
