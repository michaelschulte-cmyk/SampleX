#include "StateSerializer.h"

namespace samplex::StateSerializer
{

namespace ids
{
    static const juce::Identifier root ("SampleXState"), version ("version"), active ("activeSource"),
        sources ("Sources"), source ("Source"), cues ("Cues"), cue ("Cue"),
        id ("id"), path ("path"), frames ("frames"), rate ("sampleRate"), channels ("channels"), fileSize ("fileSize"),
        sourceId ("source"), start ("start"), end ("end"), name ("name"), colour ("colour"), locked ("locked"),
        legacyPath ("sourcePath");
}

namespace
{
    juce::int64 readInt64 (const juce::ValueTree& t, const juce::Identifier& key, juce::int64 fallback = 0)
    {
        const auto& v = t.getProperty (key);
        return v.isInt() || v.isInt64() || v.isDouble() ? static_cast<juce::int64> (v) : fallback;
    }

    std::uint64_t readId (const juce::ValueTree& t, const juce::Identifier& key)
    {
        const auto v = readInt64 (t, key);
        return v > 0 ? static_cast<std::uint64_t> (v) : 0;
    }
}

juce::ValueTree toValueTree (const ProjectState& state)
{
    juce::ValueTree root (ids::root);
    root.setProperty (ids::version, currentVersion, nullptr);
    root.setProperty (ids::active, static_cast<juce::int64> (state.activeSource.value), nullptr);

    juce::ValueTree sources (ids::sources);

    for (const auto& s : state.sources)
    {
        juce::ValueTree t (ids::source);
        t.setProperty (ids::id, static_cast<juce::int64> (s.id.value), nullptr);
        t.setProperty (ids::path, s.path, nullptr);
        t.setProperty (ids::frames, s.fingerprint.frames, nullptr);
        t.setProperty (ids::rate, s.fingerprint.sampleRate, nullptr);
        t.setProperty (ids::channels, s.fingerprint.channels, nullptr);
        t.setProperty (ids::fileSize, s.fingerprint.fileSize, nullptr);
        sources.appendChild (t, nullptr);
    }

    root.appendChild (sources, nullptr);

    juce::ValueTree cues (ids::cues);

    for (const auto& c : state.cues.cues())
    {
        juce::ValueTree t (ids::cue);
        t.setProperty (ids::id, static_cast<juce::int64> (c.id.value), nullptr);
        t.setProperty (ids::sourceId, static_cast<juce::int64> (c.source.value), nullptr);
        t.setProperty (ids::start, static_cast<juce::int64> (c.range.start), nullptr);
        t.setProperty (ids::end, static_cast<juce::int64> (c.range.end), nullptr);
        t.setProperty (ids::name, juce::String::fromUTF8 (c.name.c_str()), nullptr);
        t.setProperty (ids::colour, static_cast<juce::int64> (c.colourArgb), nullptr);
        t.setProperty (ids::locked, c.locked, nullptr);
        cues.appendChild (t, nullptr);
    }

    root.appendChild (cues, nullptr);
    return root;
}

std::optional<ProjectState> fromValueTree (const juce::ValueTree& root)
{
    if (! root.isValid() || ! root.hasType (ids::root))
        return std::nullopt;

    ProjectState state;
    const auto version = static_cast<int> (readInt64 (root, ids::version));

    if (version == 2)
    {
        // Migration: one source, no fingerprint, no cues.
        const auto path = root.getProperty (ids::legacyPath).toString();

        if (path.isNotEmpty())
        {
            state.sources.push_back ({ core::AssetId { 1 }, path, {} });
            state.activeSource = core::AssetId { 1 };
        }

        return state;
    }

    if (version != currentVersion)
        return state; // version 1 or unknown/newer: empty state, nothing is guessed

    std::map<std::uint64_t, juce::int64> sourceLengths;

    for (const auto& t : root.getChildWithName (ids::sources))
    {
        if (! t.hasType (ids::source) || state.sources.size() >= SourceManager::maxSources)
            continue;

        SourceRef ref;
        ref.id = core::AssetId { readId (t, ids::id) };
        ref.path = t.getProperty (ids::path).toString().substring (0, 4096);
        ref.fingerprint.frames = juce::jmax<juce::int64> (0, readInt64 (t, ids::frames));
        ref.fingerprint.sampleRate = juce::jlimit (0.0, 768'000.0, static_cast<double> (t.getProperty (ids::rate, 0.0)));
        ref.fingerprint.channels = static_cast<int> (juce::jlimit<juce::int64> (0, 64, readInt64 (t, ids::channels)));
        ref.fingerprint.fileSize = juce::jmax<juce::int64> (0, readInt64 (t, ids::fileSize));

        if (! ref.id.isValid() || sourceLengths.count (ref.id.value) != 0)
            continue;

        sourceLengths[ref.id.value] = ref.fingerprint.frames;
        state.sources.push_back (ref);
    }

    for (const auto& t : root.getChildWithName (ids::cues))
    {
        if (! t.hasType (ids::cue))
            continue;

        core::Cue cue;
        cue.id = core::CueId { readId (t, ids::id) };
        cue.source = core::AssetId { readId (t, ids::sourceId) };
        cue.range = { readInt64 (t, ids::start), readInt64 (t, ids::end) };
        cue.name = t.getProperty (ids::name).toString().toStdString();
        cue.colourArgb = static_cast<std::uint32_t> (readInt64 (t, ids::colour, core::cuePalette[0]) & 0xffffffff);
        cue.locked = static_cast<bool> (t.getProperty (ids::locked, false));

        const auto it = sourceLengths.find (cue.source.value);

        if (it == sourceLengths.end() || it->second <= 0)
            continue; // unknown source or unknown length: cannot validate, drop

        state.cues.restoreCue (std::move (cue), it->second);
    }

    const auto active = readId (root, ids::active);

    if (sourceLengths.count (active) != 0)
        state.activeSource = core::AssetId { active };
    else if (! state.sources.empty())
        state.activeSource = state.sources.back().id;

    return state;
}

juce::MemoryBlock toBinary (const ProjectState& state)
{
    juce::MemoryBlock block;
    juce::MemoryOutputStream stream (block, false);
    toValueTree (state).writeToStream (stream);
    return block;
}

std::optional<ProjectState> fromBinary (const void* data, size_t size)
{
    if (data == nullptr || size == 0 || size > 64 * 1024 * 1024)
        return std::nullopt;

    return fromValueTree (juce::ValueTree::readFromData (data, size));
}

} // namespace samplex::StateSerializer
