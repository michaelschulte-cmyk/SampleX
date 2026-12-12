#include "samplex/core/Cue.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace samplex::core
{

namespace
{
    float clampFinite (float v, float lo, float hi, float fallback) noexcept
    {
        return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
    }
}

void CuePlayback::sanitise() noexcept
{
    if (static_cast<int> (mode) > static_cast<int> (PlayMode::loopToggle)) mode = PlayMode::gate;
    if (static_cast<int> (loopDirection) > static_cast<int> (LoopDirection::pingPong)) loopDirection = LoopDirection::forward;
    gainDb = clampFinite (gainDb, -60.0f, 12.0f, 0.0f);
    pan = clampFinite (pan, -1.0f, 1.0f, 0.0f);
    pitchSemitones = clampFinite (pitchSemitones, -48.0f, 48.0f, 0.0f);
    fineCents = clampFinite (fineCents, -100.0f, 100.0f, 0.0f);
    attackMs = clampFinite (attackMs, 0.5f, 10'000.0f, 1.0f);
    decayMs = clampFinite (decayMs, 0.0f, 10'000.0f, 0.0f);
    sustain = clampFinite (sustain, 0.0f, 1.0f, 1.0f);
    releaseMs = clampFinite (releaseMs, 1.0f, 20'000.0f, 15.0f);
    edgeFadeMs = clampFinite (edgeFadeMs, 0.0f, 50.0f, 1.0f);
    loopCrossfadeMs = clampFinite (loopCrossfadeMs, 0.0f, 500.0f, 5.0f);
    velocitySensitivity = clampFinite (velocitySensitivity, 0.0f, 1.0f, 1.0f);
    loopStart = std::max<std::int64_t> (-1, loopStart);
    loopEnd = std::max<std::int64_t> (-1, loopEnd);
    chokeGroup = std::clamp (chokeGroup, 0, 16);
    midiNote = std::clamp (midiNote, -1, 127);
    midiChannel = std::clamp (midiChannel, 0, 16);
    if (static_cast<int> (timeMode) > static_cast<int> (TimeMode::sync)) timeMode = TimeMode::tape;
    stretch = clampFinite (stretch, 0.25f, 4.0f, 1.0f);
    syncBeats = clampFinite (syncBeats, 0.25f, 64.0f, 4.0f);
    heritage.sanitise();
}

void HeritageDna::sanitise() noexcept
{
    if (static_cast<int> (model) > static_cast<int> (HeritageModel::custom)) model = HeritageModel::off;
    if (static_cast<int> (quantizer) > static_cast<int> (HeritageQuantizer::nonlinear)) quantizer = HeritageQuantizer::linear;
    if (static_cast<int> (inputFilter) > static_cast<int> (HeritageInputFilter::none)) inputFilter = HeritageInputFilter::ideal;
    if (static_cast<int> (dac) > static_cast<int> (HeritageDac::variableClock)) dac = HeritageDac::reconstruct;
    rate = std::isfinite (rate) ? std::clamp (rate, 4000.0, 48000.0) : 26040.0;
    bits = std::clamp (bits, 4, 16);
    outputFilterHz = clampFinite (outputFilterHz, 0.0f, 20000.0f, 0.0f);
    if (outputFilterHz > 0.0f && outputFilterHz < 200.0f) outputFilterHz = 200.0f;
    outputResonance = clampFinite (outputResonance, 0.0f, 1.0f, 0.0f);
    driveDb = clampFinite (driveDb, 0.0f, 24.0f, 0.0f);
    recordSemitones = clampFinite (recordSemitones, -24.0f, 24.0f, 0.0f);
}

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
    cue.playback.midiNote = findFreeNote();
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
    cue.playback.sanitise();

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

bool CueCollection::setPlayback (CueId id, CuePlayback playback)
{
    auto* cue = findMutable (id);

    if (cue == nullptr || cue->locked)
        return false;

    playback.sanitise();
    cue->playback = playback;
    return true;
}

int CueCollection::findFreeNote (int firstNote) const noexcept
{
    for (int n = std::clamp (firstNote, 0, 127); n < 128; ++n)
        if (std::none_of (cueList.begin(), cueList.end(), [n] (const Cue& c) { return c.playback.midiNote == n; }))
            return n;

    return -1;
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
