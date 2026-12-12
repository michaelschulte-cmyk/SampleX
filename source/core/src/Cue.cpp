#include "samplex/core/Cue.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace samplex::core
{

std::optional<CueId> CueCollection::addCue (AssetId source, SamplePosition start, SamplePosition end,
                                            SamplePosition sourceLength, std::string name)
{
    if (! source.isValid() || cueList.size() >= maxCues)
        return std::nullopt;

    const auto range = makeValidRange (start, end, sourceLength);

    if (! range)
        return std::nullopt;

    Cue cue;
    cue.id = CueId { nextId++ };
    cue.source = source;
    cue.range = *range;
    cue.name = std::move (name);
    cue.colourArgb = cuePalette[(cue.id.value - 1) % std::size (cuePalette)];
    cueList.push_back (std::move (cue));
    return cueList.back().id;
}

bool CueCollection::restoreCue (Cue cue, SamplePosition sourceLength)
{
    if (! cue.id.isValid() || cueList.size() >= maxCues || find (cue.id) != nullptr)
        return false;

    const auto range = makeValidRange (cue.range.start, cue.range.end, sourceLength);

    if (! range)
        return false;

    cue.range = *range;
    cue.colourArgb |= 0xff000000u;

    if (cue.name.size() > 256)
        cue.name.resize (256);

    nextId = std::max (nextId, cue.id.value + 1);
    cueList.push_back (std::move (cue));
    return true;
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

bool CueCollection::setName (CueId id, std::string name)
{
    auto* cue = findMutable (id);

    if (cue == nullptr || cue->locked)
        return false;

    if (name.size() > 256)
        name.resize (256);

    cue->name = std::move (name);
    return true;
}

bool CueCollection::setColour (CueId id, std::uint32_t argb)
{
    auto* cue = findMutable (id);

    if (cue == nullptr)
        return false;

    cue->colourArgb = argb | 0xff000000u;
    return true;
}

void CueCollection::reassignSource (AssetId from, AssetId to)
{
    for (auto& c : cueList)
        if (c.source == from)
            c.source = to;
}

void CueCollection::clear()
{
    cueList.clear(); // ids are never reused, so nextId is kept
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
