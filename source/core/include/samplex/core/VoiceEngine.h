#pragma once

#include "samplex/core/AudioAsset.h"
#include "samplex/core/Cue.h"
#include "samplex/core/Heritage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace samplex::core
{

/** A cue as the audio thread sees it: an immutable copy inside an InstrumentSnapshot. */
struct PlayableCue
{
    CueId id;
    AssetId source;
    SourceRange range;
    CuePlayback playback;

    /** Heritage: when the cue plays a print (source is the print asset, range in print frames),
        the playback stage applies the DAC and output filter, and cursors are reported in the
        original source: position = displayOffset + printPosition * displayScale. */
    bool heritagePrint = false;
    AssetId displaySource;
    double displayOffset = 0.0, displayScale = 1.0;
};

/** How notes are turned into cues.
    slice:     each note plays the cues mapped to it.
    chromatic: every note plays one cue, transposed by (note - root).
    hybrid:    mapped notes play their cues, all other notes play the chromatic cue. */
enum class KeyMode : std::uint8_t { slice, chromatic, hybrid };

/** Immutable description of everything playable, built on the message thread and handed
    to the audio thread through a RealtimeExchange. Owns references to the assets, so assets
    stay alive as long as any snapshot that uses them. */
struct InstrumentSnapshot
{
    struct SourceEntry
    {
        AssetId id;
        AudioAssetPtr asset;
    };

    std::vector<SourceEntry> sources;
    std::vector<PlayableCue> cues;
    std::array<std::vector<int>, 128> noteMap; // note → indices into cues (layers allowed)

    /** Played on notes that no cue is mapped to (whole active source, gate), if valid. */
    bool hasFallback = false;
    PlayableCue fallback;

    /** The whole active source, for internal triggers (live chop). */
    bool hasAudition = false;
    PlayableCue audition;

    KeyMode keyMode = KeyMode::slice;
    /** Flip Studio preview: an offline render of a concept, played on an internal note. */
    bool hasConceptPreview = false;
    PlayableCue conceptPreview;

    bool hasChromatic = false;
    PlayableCue chromatic;   // its playback.midiNote is the root key (60 if unmapped)

    /** Builds the note map from the cues. Call after filling cues. */
    void rebuildNoteMap();

    [[nodiscard]] const AudioAsset* findAsset (AssetId id) const noexcept
    {
        for (const auto& s : sources)
            if (s.id == id)
                return s.asset.get();

        return nullptr;
    }
};

/** Polyphonic cue player (Phase 5).

    - Sample-accurate: the caller renders up to each MIDI event and then applies it.
    - Play modes: gate, one-shot, toggle, loop hold, loop toggle; forward or ping-pong loops,
      reverse playback, loop crossfade, choke groups, mono (self-choke) per cue,
      sustain pedal, velocity sensitivity, panic.
    - Click protection: attack ≥ 0.5 ms, short fade before the cue end, 3 ms fade for stolen,
      choked or panicked voices.
    - Transparent transposition with band-limited sinc interpolation.
    - Real-time safe: no allocation, no locks. Voices copy the cue settings at note-on, so
      editing a cue never changes a sounding voice abruptly. */
class VoiceEngine
{
public:
    static constexpr int maxPolyphony = 128;            // sounding voices
    static constexpr int numSlots = maxPolyphony + 32;  // extra slots for voices fading out
    static constexpr int maxElasticVoices = 16;         // voices with independent pitch/time at once

    struct Cursor
    {
        std::uint64_t source = 0;
        double position = -1.0; // source frames, -1 = idle
    };

    VoiceEngine();
    ~VoiceEngine();

    /** Allocates everything (including the elastic stretchers). Not real-time safe. */
    void prepare (double outputSampleRate);

    /** Host tempo for sync mode, in BPM; 0 = unknown (sync cues then use their stretch value). */
    void setTempo (double bpm) noexcept { tempo = bpm > 0.0 ? bpm : 0.0; }

    /** Global pitch for everything that plays (semitones, -48..+48), applied from the next
        render to sounding voices too. Tape cues change speed (pitch and length together, so all
        pads stay equally fast); elastic and sync cues change pitch only. */
    void setGlobalPitch (double semitones) noexcept { targetGlobalRatio = std::pow (2.0, std::clamp (semitones, -48.0, 48.0) / 12.0); }

    /** Output latency of elastic voices is compensated at the start (zero-latency start);
        this is the extra decay after a non-looping elastic cue ends, in output samples. */
    [[nodiscard]] int elasticTailSamples() const noexcept;

    void noteOn (const InstrumentSnapshot* snapshot, int channel, int note, float velocity) noexcept;

    /** Starts a cue directly, bypassing the note map (pads, live chop, audition).
        Use channel 0, which incoming MIDI never uses, and any note id to stop it later. */
    void trigger (const InstrumentSnapshot* snapshot, const PlayableCue& cue, int channel, int note, float velocity) noexcept;

    /** Source position of the newest sounding voice started with this channel/note, or -1. */
    [[nodiscard]] double positionOf (int channel, int note) const noexcept;
    void noteOff (int channel, int note) noexcept;
    void sustainPedal (int channel, bool down) noexcept;
    void allNotesOff() noexcept;  // release all voices normally
    void panic() noexcept;        // fast fade of everything

    /** Adds all voices into the output (cleared by the caller). */
    void render (const InstrumentSnapshot* snapshot, float* const* output, int numOutputChannels, int numSamples) noexcept;

    [[nodiscard]] int numSoundingVoices() const noexcept;
    [[nodiscard]] int numActiveSlots() const noexcept;

    /** Playback cursor of a voice slot, published after each render. Any thread. */
    [[nodiscard]] Cursor getCursor (int slot) const noexcept
    {
        return { cursorSource[static_cast<size_t> (slot)].load (std::memory_order_relaxed),
                 cursorPos[static_cast<size_t> (slot)].load (std::memory_order_relaxed) };
    }

private:
    enum class Stage : std::uint8_t { idle, attack, decay, sustain, release, fade };

    struct Voice
    {
        Stage stage = Stage::idle;
        CueId cue;
        AssetId source;
        SourceRange range;
        CuePlayback pb;
        int channel = 0;
        int note = -1;
        bool held = false;
        bool sustained = false;
        double position = 0.0;
        double increment = 1.0;
        int direction = 1;            // +1 forward, -1 backward
        bool looping = false;         // loop region entered
        SamplePosition loopStart = 0, loopEnd = 0, crossfade = 0;
        float env = 0.0f;
        float attackStep = 1.0f, decayStep = 0.0f, releaseStep = 1.0f, fadeStep = 1.0f;
        float edgeFadeSamples = 0.0f;
        float gainL = 1.0f, gainR = 1.0f;
        std::uint64_t age = 0;

        // Elastic (independent pitch/time).
        int elastic = -1;             // stretcher index, -1 = tape playback
        double inputRate = 1.0;       // source frames per output sample
        double inputAccumulator = 0.0;
        double elasticTranspose = 1.0; // transpose factor without the global pitch
        double sourceRate = 48000.0;
        int tailRemaining = -1;       // output samples left after the input ended, -1 = running
        bool inputEnded = false;

        // Heritage playback stage.
        HeritageDac dac = HeritageDac::reconstruct;
        double tickPhase = 0.0;       // DAC clock phase in ticks, [0, 1)
        double tickStep = 1.0;        // DAC ticks per output sample
        float heldL = 0.0f, heldR = 0.0f;
        heritage::OutputFilter filter;
        AssetId displaySource;
        double displayOffset = 0.0, displayScale = 1.0;
    };

    [[nodiscard]] bool isSounding (const Voice& v) const noexcept { return v.stage != Stage::idle && v.stage != Stage::fade; }
    void startVoice (const InstrumentSnapshot& snap, const PlayableCue& cue, int channel, int note, float velocity, float extraSemitones = 0.0f) noexcept;
    void toggleOrStart (const InstrumentSnapshot& snap, const PlayableCue& cue, int channel, int note, float velocity, float extraSemitones) noexcept;
    void release (Voice& v) noexcept;
    void fadeOut (Voice& v) noexcept;
    Voice* allocate() noexcept;
    bool advanceEnvelope (Voice& v) noexcept; // false when the voice has finished
    void renderVoice (Voice& v, const AudioAsset& asset, float* const* out, int numOut, int numSamples) noexcept;
    void renderElastic (Voice& v, const AudioAsset& asset, float* const* out, int numOut, int numSamples) noexcept;
    bool startElastic (Voice& v, const AudioAsset& asset, double timeFactor, double semitones) noexcept;
    int readElasticInput (Voice& v, const AudioAsset& asset, float* left, float* right, int frames) noexcept;
    [[nodiscard]] double timeFactorFor (const CuePlayback&, SourceRange, double sourceRate) const noexcept;
    void freeElastic (Voice& v) noexcept;

    struct ElasticPool;
    std::unique_ptr<ElasticPool> elasticPool;
    double tempo = 0.0;
    double globalRatio = 1.0, targetGlobalRatio = 1.0;

    std::array<Voice, numSlots> voices {};
    std::array<bool, 17> pedalDown {};
    std::array<std::atomic<std::uint64_t>, numSlots> cursorSource {};
    std::array<std::atomic<double>, numSlots> cursorPos {};
    double outputRate = 48000.0;
    float fastFadeStep = 1.0f;
    std::uint64_t ageCounter = 0;
};

} // namespace samplex::core
