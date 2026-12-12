#include "samplex/core/Cue.h"

#include <algorithm>
#include <utility>

namespace samplex::core
{

std::optional<CueId> CueCollection::addCue (AssetId source, SamplePosition start, SamplePosition end,
                                            SamplePosition sourceLength, std::string name)
{
    if (! source.isValid())
        return std::nullopt;

    const auto range = makeValidRange (start, end, sourceLength);

    if (! range)
        return std::nullopt;

    Cue cue;
    cue.id = CueId { nextId++ };
    cue.source = source;
    cue.range = *range;
    cue.name = std::move (name);
    cueList.push_back (std::move (cue));
    return cueList.back().id;
}

bool CueCollection::removeCue (CueId id)
{
    const auto it = std::find_if (cueList.begin(), cueList.end(), [id] (const Cue& c) { return c.id == id; });

    if (it == cueList.end() || it->locked)
        return false;

    cueList.erase (it);
    return true;
}

bool CueCollection::setRange (CueId id, SamplePosition start, SamplePosition end, SamplePosition sourceLength)
{
    auto* cue = findMutable (id);

    if (cue == nullptr || cue->locked)
        return false;

    const auto range = makeValidRange (start, end, sourceLength);

    if (! range)
        return false;

    cue->range = *range;
    return true;
}

bool CueCollection::setLocked (CueId id, bool locked)
{
    auto* cue = findMutable (id);

    if (cue == nullptr)
        return false;

    cue->locked = locked;
    return true;
}

const Cue* CueCollection::find (CueId id) const noexcept
{
    const auto it = std::find_if (cueList.begin(), cueList.end(), [id] (const Cue& c) { return c.id == id; });
    return it != cueList.end() ? &*it : nullptr;
}

Cue* CueCollection::findMutable (CueId id) noexcept
{
    return const_cast<Cue*> (std::as_const (*this).find (id));
}

std::vector<CueId> CueCollection::cuesAt (SamplePosition pos) const
{
    std::vector<CueId> result;

    for (const auto& c : cueList)
        if (c.range.contains (pos))
            result.push_back (c.id);

    return result;
}

} // namespace samplex::core
