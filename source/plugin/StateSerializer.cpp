#include "StateSerializer.h"

namespace samplex::StateSerializer
{

namespace ids
{
    static const juce::Identifier root ("SampleXState"), version ("version"), active ("activeSource"),
        sources ("Sources"), source ("Source"), cues ("Cues"), cue ("Cue"),
        id ("id"), path ("path"), frames ("frames"), rate ("sampleRate"), channels ("channels"), fileSize ("fileSize"),
        sourceId ("source"), start ("start"), end ("end"), name ("name"), colour ("colour"), locked ("locked"),
        legacyPath ("sourcePath"),
        playback ("Playback"), mode ("mode"), loopDir ("loopDirection"), reverse ("reverse"), mono ("mono"),
        gain ("gainDb"), pan ("pan"), pitch ("pitch"), fine ("fine"), attack ("attack"), decay ("decay"),
        sustain ("sustain"), release ("release"), edgeFade ("edgeFade"), loopXfade ("loopCrossfade"),
        velSens ("velocitySensitivity"), loopStart ("loopStart"), loopEnd ("loopEnd"), choke ("choke"),
        note ("note"), channel ("channel"), keyMode ("keyMode"), chromaticCue ("chromaticCue"),
        layerOnCollision ("layerOnCollision"), outputDb ("outputDb"), globalPitch ("globalPitch"), globalFine ("globalFine"),
        fxTape ("fxTape"), fxCrush ("fxCrush"), fxFilter ("fxFilter"), fxSpace ("fxSpace"),
        timeMode ("timeMode"), stretch ("stretch"), syncBeats ("syncBeats"),
        heritage ("Heritage"), hModel ("model"), hRate ("rate"), hBits ("bits"), hQuant ("quantizer"),
        hInput ("inputFilter"), hDac ("dac"), hFilter ("filterHz"), hReso ("resonance"), hDrive ("driveDb"),
        hRecPitch ("recordSemitones"),
        media ("SourceDna"), mType ("type"), mCharacter ("character"), mNoise ("noise"), mDrive ("driveDb"),
        mWow ("wow"), mWear ("wear"), mSpeed ("tapeSpeed"), mSeed ("seed"), mMatch ("levelMatch");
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

    float readFloat (const juce::ValueTree& t, const juce::Identifier& key, float fallback)
    {
        const auto& v = t.getProperty (key);
        return v.isInt() || v.isInt64() || v.isDouble() ? static_cast<float> (static_cast<double> (v)) : fallback;
    }

    juce::ValueTree playbackToTree (const core::CuePlayback& p)
    {
        juce::ValueTree t (ids::playback);
        t.setProperty (ids::mode, static_cast<int> (p.mode), nullptr);
        t.setProperty (ids::loopDir, static_cast<int> (p.loopDirection), nullptr);
        t.setProperty (ids::reverse, p.reverse, nullptr);
        t.setProperty (ids::mono, p.mono, nullptr);
        t.setProperty (ids::gain, p.gainDb, nullptr);
        t.setProperty (ids::pan, p.pan, nullptr);
        t.setProperty (ids::pitch, p.pitchSemitones, nullptr);
        t.setProperty (ids::fine, p.fineCents, nullptr);
        t.setProperty (ids::attack, p.attackMs, nullptr);
        t.setProperty (ids::decay, p.decayMs, nullptr);
        t.setProperty (ids::sustain, p.sustain, nullptr);
        t.setProperty (ids::release, p.releaseMs, nullptr);
        t.setProperty (ids::edgeFade, p.edgeFadeMs, nullptr);
        t.setProperty (ids::loopXfade, p.loopCrossfadeMs, nullptr);
        t.setProperty (ids::velSens, p.velocitySensitivity, nullptr);
        t.setProperty (ids::loopStart, static_cast<juce::int64> (p.loopStart), nullptr);
        t.setProperty (ids::loopEnd, static_cast<juce::int64> (p.loopEnd), nullptr);
        t.setProperty (ids::choke, p.chokeGroup, nullptr);
        t.setProperty (ids::note, p.midiNote, nullptr);
        t.setProperty (ids::channel, p.midiChannel, nullptr);
        t.setProperty (ids::timeMode, static_cast<int> (p.timeMode), nullptr);
        t.setProperty (ids::stretch, p.stretch, nullptr);
        t.setProperty (ids::syncBeats, p.syncBeats, nullptr);

        if (p.heritage.isActive())
        {
            const auto& h = p.heritage;
            juce::ValueTree ht (ids::heritage);
            ht.setProperty (ids::hModel, static_cast<int> (h.model), nullptr);
            ht.setProperty (ids::hRate, h.rate, nullptr);
            ht.setProperty (ids::hBits, h.bits, nullptr);
            ht.setProperty (ids::hQuant, static_cast<int> (h.quantizer), nullptr);
            ht.setProperty (ids::hInput, static_cast<int> (h.inputFilter), nullptr);
            ht.setProperty (ids::hDac, static_cast<int> (h.dac), nullptr);
            ht.setProperty (ids::hFilter, h.outputFilterHz, nullptr);
            ht.setProperty (ids::hReso, h.outputResonance, nullptr);
            ht.setProperty (ids::hDrive, h.driveDb, nullptr);
            ht.setProperty (ids::hRecPitch, h.recordSemitones, nullptr);
            t.appendChild (ht, nullptr);
        }

        return t;
    }

    /** Missing or malformed properties keep their defaults; sanitise() clamps the rest. */
    core::CuePlayback playbackFromTree (const juce::ValueTree& t)
    {
        core::CuePlayback p;

        if (! t.isValid())
            return p;

        const auto mode = readInt64 (t, ids::mode, 0);
        p.mode = mode >= 0 && mode <= static_cast<int> (core::PlayMode::loopToggle) ? static_cast<core::PlayMode> (mode) : core::PlayMode::gate;
        p.loopDirection = readInt64 (t, ids::loopDir, 0) == 1 ? core::LoopDirection::pingPong : core::LoopDirection::forward;
        p.reverse = static_cast<bool> (t.getProperty (ids::reverse, false));
        p.mono = static_cast<bool> (t.getProperty (ids::mono, false));
        p.gainDb = readFloat (t, ids::gain, p.gainDb);
        p.pan = readFloat (t, ids::pan, p.pan);
        p.pitchSemitones = readFloat (t, ids::pitch, p.pitchSemitones);
        p.fineCents = readFloat (t, ids::fine, p.fineCents);
        p.attackMs = readFloat (t, ids::attack, p.attackMs);
        p.decayMs = readFloat (t, ids::decay, p.decayMs);
        p.sustain = readFloat (t, ids::sustain, p.sustain);
        p.releaseMs = readFloat (t, ids::release, p.releaseMs);
        p.edgeFadeMs = readFloat (t, ids::edgeFade, p.edgeFadeMs);
        p.loopCrossfadeMs = readFloat (t, ids::loopXfade, p.loopCrossfadeMs);
        p.velocitySensitivity = readFloat (t, ids::velSens, p.velocitySensitivity);
        p.loopStart = readInt64 (t, ids::loopStart, -1);
        p.loopEnd = readInt64 (t, ids::loopEnd, -1);
        p.chokeGroup = static_cast<int> (juce::jlimit<juce::int64> (0, 16, readInt64 (t, ids::choke, 0)));
        p.midiNote = static_cast<int> (juce::jlimit<juce::int64> (-1, 127, readInt64 (t, ids::note, -1)));
        p.midiChannel = static_cast<int> (juce::jlimit<juce::int64> (0, 16, readInt64 (t, ids::channel, 0)));
        const auto tm = readInt64 (t, ids::timeMode, 0);
        p.timeMode = tm == 1 ? core::TimeMode::elastic : tm == 2 ? core::TimeMode::sync : core::TimeMode::tape;
        p.stretch = readFloat (t, ids::stretch, p.stretch);
        p.syncBeats = readFloat (t, ids::syncBeats, p.syncBeats);

        if (const auto ht = t.getChildWithName (ids::heritage); ht.isValid())
        {
            auto& h = p.heritage;
            const auto enumOf = [&ht] (const juce::Identifier& key, int max)
            {
                const auto v = readInt64 (ht, key, 0);
                return static_cast<std::uint8_t> (v >= 0 && v <= max ? v : 0);
            };
            h.model = static_cast<core::HeritageModel> (enumOf (ids::hModel, static_cast<int> (core::HeritageModel::custom)));
            h.quantizer = static_cast<core::HeritageQuantizer> (enumOf (ids::hQuant, 1));
            h.inputFilter = static_cast<core::HeritageInputFilter> (enumOf (ids::hInput, 2));
            h.dac = static_cast<core::HeritageDac> (enumOf (ids::hDac, 2));
            const auto& rate = ht.getProperty (ids::hRate);
            h.rate = rate.isDouble() || rate.isInt() || rate.isInt64() ? static_cast<double> (rate) : h.rate;
            h.bits = static_cast<int> (juce::jlimit<juce::int64> (4, 16, readInt64 (ht, ids::hBits, 12)));
            h.outputFilterHz = readFloat (ht, ids::hFilter, 0.0f);
            h.outputResonance = readFloat (ht, ids::hReso, 0.0f);
            h.driveDb = readFloat (ht, ids::hDrive, 0.0f);
            h.recordSemitones = readFloat (ht, ids::hRecPitch, 0.0f);
        }

        return p;
    }
}

juce::ValueTree toValueTree (const ProjectState& state)
{
    juce::ValueTree root (ids::root);
    root.setProperty (ids::version, currentVersion, nullptr);
    root.setProperty (ids::active, static_cast<juce::int64> (state.activeSource.value), nullptr);
    root.setProperty (ids::keyMode, static_cast<int> (state.keyMode), nullptr);
    root.setProperty (ids::chromaticCue, static_cast<juce::int64> (state.chromaticCue.value), nullptr);
    root.setProperty (ids::layerOnCollision, state.layerOnCollision, nullptr);
    root.setProperty (ids::outputDb, state.outputDb, nullptr);
    root.setProperty (ids::globalPitch, state.globalPitch, nullptr);
    root.setProperty (ids::globalFine, state.globalFine, nullptr);
    root.setProperty (ids::fxTape, state.fxTape, nullptr);
    root.setProperty (ids::fxCrush, state.fxCrush, nullptr);
    root.setProperty (ids::fxFilter, state.fxFilter, nullptr);
    root.setProperty (ids::fxSpace, state.fxSpace, nullptr);

    {
        juce::ValueTree m (ids::media);
        m.setProperty (ids::mType, static_cast<int> (state.media.type), nullptr);
        m.setProperty (ids::mCharacter, state.media.character, nullptr);
        m.setProperty (ids::mNoise, state.media.noise, nullptr);
        m.setProperty (ids::mDrive, state.media.driveDb, nullptr);
        m.setProperty (ids::mWow, state.media.wow, nullptr);
        m.setProperty (ids::mWear, state.media.wear, nullptr);
        m.setProperty (ids::mSpeed, state.media.tapeSpeed, nullptr);
        m.setProperty (ids::mSeed, static_cast<juce::int64> (state.media.seed), nullptr);
        m.setProperty (ids::mMatch, state.media.levelMatch, nullptr);
        root.appendChild (m, nullptr);
    }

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
        t.appendChild (playbackToTree (c.playback), nullptr);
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

    if (version != 3 && version != 4 && version != currentVersion)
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

    int nextLegacyNote = 36; // v3 had no note mapping: map cues chromatically from C1, like new cues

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

        if (version >= 4)
            cue.playback = playbackFromTree (t.getChildWithName (ids::playback));
        else
            cue.playback.midiNote = nextLegacyNote < 128 ? nextLegacyNote++ : -1;

        const auto it = sourceLengths.find (cue.source.value);

        if (it == sourceLengths.end() || it->second <= 0)
            continue; // unknown source or unknown length: cannot validate, drop

        state.cues.restoreCue (std::move (cue), it->second);
    }

    if (version >= 4)
    {
        const auto mode = readInt64 (root, ids::keyMode, 0);
        state.keyMode = mode == 1 ? core::KeyMode::chromatic : mode == 2 ? core::KeyMode::hybrid : core::KeyMode::slice;
        state.layerOnCollision = static_cast<bool> (root.getProperty (ids::layerOnCollision, false));
        const auto db = readFloat (root, ids::outputDb, 0.0f);
        state.outputDb = std::isfinite (db) ? juce::jlimit (-48.0f, 6.0f, db) : 0.0f;
        const auto gp = readFloat (root, ids::globalPitch, 0.0f), gf = readFloat (root, ids::globalFine, 0.0f);
        state.globalPitch = std::isfinite (gp) ? juce::jlimit (-24.0f, 24.0f, gp) : 0.0f;
        state.globalFine = std::isfinite (gf) ? juce::jlimit (-100.0f, 100.0f, gf) : 0.0f;
        const auto unit = [&root] (const juce::Identifier& key, float lo)
        {
            const auto v = readFloat (root, key, 0.0f);
            return std::isfinite (v) ? juce::jlimit (lo, 1.0f, v) : 0.0f;
        };
        state.fxTape = unit (ids::fxTape, 0.0f);
        state.fxCrush = unit (ids::fxCrush, 0.0f);
        state.fxFilter = unit (ids::fxFilter, -1.0f);
        state.fxSpace = unit (ids::fxSpace, 0.0f);

        if (const auto m = root.getChildWithName (ids::media); m.isValid())
        {
            core::MediaDna d;
            d.type = static_cast<core::MediaType> (juce::jlimit<juce::int64> (0, 255, readInt64 (m, ids::mType, 0)));
            d.character = readFloat (m, ids::mCharacter, d.character);
            d.noise = readFloat (m, ids::mNoise, d.noise);
            d.driveDb = readFloat (m, ids::mDrive, d.driveDb);
            d.wow = readFloat (m, ids::mWow, d.wow);
            d.wear = readFloat (m, ids::mWear, d.wear);
            d.tapeSpeed = static_cast<int> (juce::jlimit<juce::int64> (0, 2, readInt64 (m, ids::mSpeed, 1)));
            d.seed = static_cast<std::uint32_t> (readInt64 (m, ids::mSeed, 1) & 0xffffffff);
            d.levelMatch = static_cast<bool> (m.getProperty (ids::mMatch, true));
            d.sanitise();
            state.media = d;
        }

        if (const core::CueId chromatic { readId (root, ids::chromaticCue) }; state.cues.find (chromatic) != nullptr)
            state.chromaticCue = chromatic;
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
