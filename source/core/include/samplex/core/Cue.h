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

/** Identifier of an immutable source audio asset (session-local). */
struct AssetId
{
    std::uint64_t value = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept { return value != 0; }
    friend constexpr bool operator== (AssetId, AssetId) = default;
};

/** Cue colour palette from docs/DESIGN_SYSTEM.md (cue families). */
/** 16 slice colours in families (orange, green, teal, red, yellow, blue, violet, pink, grey),
    taken from Michael's design reference. Cue n gets colour (n - 1) % 16. */
inline constexpr std::uint32_t cuePalette[] = {
    0xffe09a3e, 0xffa9b85a, 0xff7db27a, 0xff62a8b0, 0xffd9654f, 0xffd9784a, 0xffd8b44a, 0xffd4a63e,
    0xff4f87b8, 0xff5a7fc0, 0xff7c72c0, 0xff9a6fb8, 0xffc064a6, 0xffd26c8e, 0xff8e9aa0, 0xffe3a240 };

/** How a cue reacts to note-on / note-off. */
enum class PlayMode : std::uint8_t
{
    gate,        // plays while the note is held, release on note-off
    oneShot,     // plays to the end, note-off ignored
    toggle,      // first note starts, next note stops
    loopHold,    // loops the loop region while held
    loopToggle,  // loops until the next note
};

enum class LoopDirection : std::uint8_t { forward, pingPong };

/** Per-cue playback settings. Values are validated by sanitise(). */
/** How a cue's pitch and length relate (Phase 8).
    tape:    speed changes pitch and length together (classic sampler).
    elastic: pitch and length are independent; length = original × stretch.
    sync:    length follows the host tempo: the cue lasts syncBeats beats. */
enum class TimeMode : std::uint8_t { tape, elastic, sync };

/** Heritage (Phase 10): a machine character applied to a cue. All models are "inspired by"
    historic samplers from public documentation; no hardware was measured (HERITAGE_RESEARCH.md).
    Record stage (offline print): drive -> record pitch -> input filter -> resample to the machine
    rate -> quantise. Playback stage (per voice): DAC behaviour and output filter. */
enum class HeritageModel : std::uint8_t { off, h60, h950, h1200, h3000, custom };
enum class HeritageQuantizer : std::uint8_t { linear, nonlinear };      // nonlinear = companded (hypothesis)
enum class HeritageInputFilter : std::uint8_t { ideal, butterworth, none };
enum class HeritageDac : std::uint8_t { reconstruct, dropSample, variableClock };

struct HeritageDna
{
    HeritageModel model = HeritageModel::off;
    double rate = 26040.0;                  // machine sample rate, 4000 .. 48000 Hz
    int bits = 12;                          // 4 .. 16
    HeritageQuantizer quantizer = HeritageQuantizer::linear;
    HeritageInputFilter inputFilter = HeritageInputFilter::ideal;
    HeritageDac dac = HeritageDac::dropSample;
    float outputFilterHz = 0.0f;            // 0 = off, else 200 .. 20000
    float outputResonance = 0.0f;           // 0 .. 1
    float driveDb = 0.0f;                   // 0 .. 24, input stage before the converter
    float recordSemitones = 0.0f;           // -24 .. +24, pitch while "sampling" (45 RPM trick)

    [[nodiscard]] bool isActive() const noexcept { return model != HeritageModel::off; }
    void sanitise() noexcept;
    friend bool operator== (const HeritageDna&, const HeritageDna&) = default;
};

struct CuePlayback
{
    PlayMode mode = PlayMode::gate;
    LoopDirection loopDirection = LoopDirection::forward;
    bool reverse = false;
    bool mono = false;              // true: a new trigger fades the previous voice of this cue
    float gainDb = 0.0f;            // -60 .. +12
    float pan = 0.0f;               // -1 .. +1
    float pitchSemitones = 0.0f;    // -48 .. +48 (coupled tape-style until Elastic, Phase 8)
    float fineCents = 0.0f;         // -100 .. +100
    float attackMs = 1.0f;          // >= 0.5 to avoid clicks
    float decayMs = 0.0f;
    float sustain = 1.0f;           // 0 .. 1
    float releaseMs = 15.0f;        // >= 1
    float edgeFadeMs = 1.0f;        // short fade at the cue end to avoid clicks, 0 .. 50
    float loopCrossfadeMs = 5.0f;   // 0 .. 500
    float velocitySensitivity = 1.0f; // 0 = fixed level, 1 = full velocity
    std::int64_t loopStart = -1;    // -1 = cue start (source frames)
    std::int64_t loopEnd = -1;      // -1 = cue end
    int chokeGroup = 0;             // 0 = none, 1 .. 16
    int midiNote = -1;              // -1 = not mapped, 0 .. 127
    int midiChannel = 0;            // 0 = any, 1 .. 16
    TimeMode timeMode = TimeMode::tape;
    float stretch = 1.0f;           // elastic: output length / original length, 0.25 .. 4
    float syncBeats = 4.0f;         // sync: length in beats at the host tempo, 0.25 .. 64
    HeritageDna heritage;

    void sanitise() noexcept;
    friend bool operator== (const CuePlayback&, const CuePlayback&) = default;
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
    std::uint32_t colourArgb = cuePalette[0];
    bool locked = false;
    CuePlayback playback;

    friend bool operator== (const Cue&, const Cue&) = default;
};

/** Owns the cues of one instrument. Message-thread only; the audio thread receives
    immutable snapshots (Phase 5). The collection is a value type so that undo can
    store and restore complete snapshots. */
class CueCollection
{
public:
    static constexpr std::size_t maxCues = 4096; // resource limit for untrusted state

    /** Creates a cue. Returns nothing if the range is invalid or the limit is reached. */
    std::optional<CueId> addCue (AssetId source, SamplePosition start, SamplePosition end,
                                 SamplePosition sourceLength, std::string name = {});

    /** Inserts a cue read from saved state, keeping its id. Rejects duplicates and invalid
        ids; clamps the range to the source. Returns false if the cue was rejected. */
    bool restoreCue (Cue cue, SamplePosition sourceLength);

    bool removeCue (CueId id);

    /** Changes only the given cue. Neighbouring or overlapping cues are never modified.
        Fails for locked cues and invalid ranges. */
    bool setRange (CueId id, SamplePosition start, SamplePosition end, SamplePosition sourceLength);

    bool setLocked (CueId id, bool locked);
    bool setName (CueId id, std::string name);
    bool setColour (CueId id, std::uint32_t argb);

    /** Replaces the playback settings (sanitised). Fails for locked cues. */
    bool setPlayback (CueId id, CuePlayback playback);

    /** Lowest MIDI note >= firstNote that no cue uses yet, or -1. */
    [[nodiscard]] int findFreeNote (int firstNote = 36) const noexcept;

    /** Re-points all cues to a new asset id (e.g. after relinking a missing file). */
    void reassignSource (AssetId from, AssetId to);

    void clear();

    [[nodiscard]] const Cue* find (CueId id) const noexcept;
    [[nodiscard]] const std::vector<Cue>& cues() const noexcept { return cueList; }
    [[nodiscard]] std::size_t size() const noexcept { return cueList.size(); }
    [[nodiscard]] std::uint64_t peekNextId() const noexcept { return nextId; }

    /** All cues whose range contains the given source position (overlaps allowed). */
    [[nodiscard]] std::vector<CueId> cuesAt (SamplePosition pos) const;

    friend bool operator== (const CueCollection&, const CueCollection&) = default;

private:
    Cue* findMutable (CueId id) noexcept;

    std::vector<Cue> cueList;
    std::uint64_t nextId = 1;
};

} // namespace samplex::core
