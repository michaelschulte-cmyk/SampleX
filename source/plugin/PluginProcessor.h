#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "HeritagePrinter.h"
#include "MediaPrinter.h"
#include "MasterFx.h"
#include "OutputRecorder.h"
#include "SourceManager.h"
#include "StateSerializer.h"
#include "samplex/core/Cue.h"
#include "samplex/core/Flip.h"
#include "samplex/core/StemSplit.h"
#include "samplex/core/VoiceEngine.h"
#include "samplex/core/RealtimeExchange.h"
#include "samplex/core/SpscQueue.h"
#include "samplex/core/UndoHistory.h"

#include <mutex>

namespace samplex
{

/** Sources, cues with undo/redo, full project recall and cue playback (Phase 5).

    The message thread builds an immutable InstrumentSnapshot (cues, note map, asset
    references) whenever something playable changes and hands it to the audio thread
    through a RealtimeExchange. The audio thread only reads snapshots.

    Threading: everything except processBlock runs on the message thread. Host calls to
    get/setStateInformation from other threads are handled through a cached state blob
    and a pending-state slot (see docs/REALTIME_SAFETY.md). */
class SampleXProcessor final : public juce::AudioProcessor,
                               private juce::Timer
{
public:
    SampleXProcessor();
    ~SampleXProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Sources (message thread) -------------------------------------------------
    /** Adds the file as a new source and makes it active. Existing sources and cues stay. */
    void loadFile (const juce::File& file);
    void relinkActiveSource (const juce::File& file);
    void setActiveSource (core::AssetId id);
    [[nodiscard]] core::AssetId getActiveSourceId() const noexcept { return activeSource; }
    [[nodiscard]] const SourceManager::Slot* getActiveSlot() const noexcept { return sources.find (activeSource); }
    [[nodiscard]] const SourceManager& getSources() const noexcept { return sources; }
    [[nodiscard]] AssetLoader& getLoader() noexcept { return sources.getLoader(); }

    // Cues (message thread, every change is undoable) ----------------------------
    std::optional<core::CueId> addCue (core::SourceRange range);
    bool deleteCue (core::CueId id);
    bool toggleCueLock (core::CueId id);
    bool setCuePlayback (core::CueId id, const core::CuePlayback& playback);
    /** Moves or resizes a cue (locked cues refuse). Inside a gesture (a drag) the change is
        heard at once and committed as one undo step at the end. When the whole cue moves,
        its loop points move with it. */
    bool setCueRange (core::CueId id, core::SourceRange range);

    /** Groups continuous edits (a knob drag) into one undo step: changes between begin and
        end are heard immediately but committed once, at the end. */
    void beginCueEditGesture();
    void endCueEditGesture();
    /** Batch edit: the same change on several cues (locked ones skipped), one undo step
        (or part of the running gesture). Returns how many changed. */
    int applyToCues (const std::vector<core::CueId>& ids, const std::function<void (core::CuePlayback&)>& change);

    // Mapping (Phase 6, message thread) ----------------------------------------------
    /** Maps a note to a cue (one undo step). With "replace" collision handling, other
        unlocked cues on that note lose it; with "layer" they keep it and play together. */
    bool assignNote (core::CueId id, int note);
    // Pads (message thread, one undo step each) -------------------------------------------
    /** Swaps everything mapped to two notes (locked cues stay where they are). */
    bool swapPads (int noteA, int noteB);
    /** Copies the cue(s) of one pad to another as new, independent cues (same settings). With
        replace collision handling the target pad's unlocked cues give up their note. */
    bool duplicatePad (int fromNote, int toNote);
    /** Audio dropped on a pad: loads the file as a new source; once it is decoded, the whole
        file becomes a cue on that note (Hold mode). */
    void loadFileToPad (const juce::File& file, int note);

    /** Method C: a dragged waveform selection becomes a cue on the pad's note. */
    std::optional<core::CueId> addCueOnNote (core::SourceRange range, int note, int midiChannel = 0);

    /** Methods A and B: the next incoming note (MIDI or pad) is mapped to this cue and not
        played. An invalid id disarms. */
    void armLearn (core::CueId id);

    /** Hold. Press. Play.: while the waveform is held, the next note (MIDI or pad) creates a
        cue over this range on that note (and MIDI channel), is consumed, and the cue plays
        from the next press. An empty range disarms. */
    void armCreate (core::SourceRange range);
    [[nodiscard]] bool isCreateArmed() const noexcept { return pendingCreate.has_value(); }
    /** The cue the last hold-and-press made (cleared by the GUI once shown). */
    [[nodiscard]] core::CueId takeCreatedByHold() noexcept { return std::exchange (createdByHold, core::CueId {}); }
    /** What the last mapping did, including notes taken from other cues (never silent).
        With the time (ms counter) it was set. */
    [[nodiscard]] std::pair<juce::String, juce::uint32> getMappingMessage() const { return { mappingMessage, mappingMessageTime }; }
    [[nodiscard]] core::CueId getLearnTarget() const noexcept { return learnTarget; }

    /** Method D: plays the active source from the start; every note pressed meanwhile marks
        a slice start at the exact playback position. Stopping (or reaching the end) turns the
        marks into cues mapped to the notes pressed, as one undo step. */
    void startLiveChop();
    void stopLiveChop();
    [[nodiscard]] bool isLiveChopping() const noexcept { return chopping; }
    [[nodiscard]] size_t getNumChopMarks() const noexcept { return chopMarks.size(); }

    /** Plays the whole active source from the start (Play button / space bar). Stops at the
        end or with stopPreview(). */
    void startPreview();
    void stopPreview();
    [[nodiscard]] bool isPreviewing() const noexcept { return previewing; }

    // Recording and export (message thread) ------------------------------------------
    /** Folder for exports: Music/SampleX Exports (recordings in its "Recordings" subfolder). */
    [[nodiscard]] static juce::File getExportFolder();
    /** Records the output (everything that plays) to a new WAV in the Recordings folder. */
    bool startRecording();
    void stopRecording();
    [[nodiscard]] const OutputRecorder& getRecorder() const noexcept { return recorder; }
    /** Renders the cue offline exactly as it sounds (pitch, Heritage, global pitch, master
        effects and output level), repeated until at least `seconds`. Empty if not playable.
        Loop modes are held for `seconds`. */
    [[nodiscard]] juce::AudioBuffer<float> bounceCue (core::CueId id, double seconds, double& sampleRate, bool repeat = true) const;

    /** RESAMPLE: renders the cue as it sounds (one pass; loops held for one cycle of their
        length) into a 24-bit WAV in the export folder's "Resampled" folder and loads it as a
        new source. The original stays. Returns the file (non-existent on failure). */
    juce::File resampleCue (core::CueId id);

    // SmartCut (Phase 9, message thread) ---------------------------------------------
    enum class SmartCutMode { transients, equal, beats };
    struct SmartCutRequest
    {
        SmartCutMode mode = SmartCutMode::transients;
        std::optional<core::SourceRange> range;   // empty = whole active source
        float sensitivity = 0.5f;
        int slices = 8;
        double beats = 1.0;
        double bpm = 0.0;                        // 0 = host tempo, else 120
    };
    /** Cut positions for the active source (nothing is changed). Empty while the source is
        still loading. */
    [[nodiscard]] std::vector<core::SamplePosition> analyseSmartCut (const SmartCutRequest&) const;
    /** The analysis itself, safe on any thread: range and bpm must already be resolved
        (bpm 0 = 120). Used by the GUI's background analysis for long files. */
    [[nodiscard]] static std::vector<core::SamplePosition> computeSmartCut (const core::AudioAsset&, const SmartCutRequest&);
    /** Range a request works on: the given one clipped to the source, or the whole source. */
    [[nodiscard]] core::SourceRange smartCutRange (const SmartCutRequest&) const;
    /** Turns the cuts into cues on the next free notes, as one undo step. Returns how many.
        With skipSilent, slices that never rise above -60 dBFS (lead-in silence before the
        first hit) are left out. */
    int applySmartCut (core::SourceRange range, const std::vector<core::SamplePosition>& cuts, bool skipSilent = false);
    /** The slices applySmartCut would create. */
    [[nodiscard]] std::vector<core::SourceRange> smartCutSlices (core::SourceRange range, const std::vector<core::SamplePosition>& cuts, bool skipSilent) const;
    /** Last tempo the host reported, 0 if none. */
    [[nodiscard]] double getHostTempo() const noexcept { return hostTempo.load (std::memory_order_relaxed); }

    // Flip (Phase 12, message thread) ---------------------------------------------------
    /** Puts a flip on the pads of one bank (notes 36 + 16 * bank ...), as one undo step.
        Unlocked cues on those notes are removed; locked ones keep their pad, which the flip
        then skips (lock what you like, generate again for the rest). The flip's
        cues are new cues of the active source. Returns how many were made. */
    int applyFlip (const core::FlipResult& flip, int bank = 0);

    /** Flip Studio preview: renders the concept's pads one after another (one step each, as
        they would sound: pitch, reverse, sampling machine, Source DNA) offline and plays it.
        Nothing on the pads changes. Returns the length in seconds (0 if nothing to play). */
    double previewFlip (const core::FlipResult& flip, double stepSeconds);
    void stopFlipPreview();
    [[nodiscard]] bool isFlipPreviewing() const noexcept;
    /** The offline render previewFlip plays (for tests and export). */
    [[nodiscard]] juce::AudioBuffer<float> renderFlip (const core::FlipResult& flip, double stepSeconds, double& sampleRate) const;
    /** Writes a MIDI file that plays the concept's pads once each, a quarter note apart, at
        the tempo, on the notes of the bank. In the export folder's "Flips" folder. */
    juce::File exportFlipMidi (const core::FlipResult& flip, int bank, double bpm) const;

    // Stems (trained model, background thread) ------------------------------------------
    /** Splits the active source into vocals, drums, bass and other with the installed model
        (Spleeter 4 stems), writes 24-bit WAVs to the export folder's "Stems" folder and adds
        them as new sources. The original stays. Returns false if busy, no source or no model. */
    bool startStemSplit();
    void cancelStemSplit();
    struct StemStatus
    {
        bool running = false;
        float progress = 0.0f;
        juce::String message;   // last result or error
        juce::uint32 messageTime = 0;
        bool failed = false;    // message is an error (not a cancel)
        int serial = 0;         // changes with every new message
    };
    [[nodiscard]] StemStatus getStemStatus() const;
    [[nodiscard]] static bool isStemModelInstalled();
    /** Files of the last finished split (for tests). */
    [[nodiscard]] const juce::Array<juce::File>& getLastStemFiles() const noexcept { return lastStemFiles; }

    // Source DNA (virtual recording medium, before Heritage) ---------------------------
    /** One medium for all sources. Rendered offline per source; until the print is ready the
        original plays. Part of the project, one undo-free setting like the master effects. */
    void setMediaDna (const core::MediaDna& dna);
    [[nodiscard]] const core::MediaDna& getMediaDna() const noexcept { return mediaDna; }
    /** A/B: true plays the original sources (the medium stays selected). Not saved. */
    void setMediaCompare (bool playOriginal);
    [[nodiscard]] bool getMediaCompare() const noexcept { return mediaCompare; }
    [[nodiscard]] bool isMediaRendering() const noexcept { return mediaPrinter.isBusy(); }

    /** Sampling machine for every unlocked cue of the active source, one undo step.
        Returns how many cues changed. */
    int setHeritageForAll (core::HeritageModel model);

    // Heritage (Phase 10) ---------------------------------------------------------
    /** True while the cue's print (record stage) is being rendered; it plays dry meanwhile. */
    [[nodiscard]] bool isHeritageRendering (core::CueId id) const { return heritagePrinter.isRendering (id); }
    [[nodiscard]] bool isHeritageBusy() const { return heritagePrinter.isBusy(); }

    /** Full level: every note plays at full velocity (MIDI and pads), like the classic
        hardware switch. Not saved with the project; a performance switch. */
    void setFullLevel (bool on) noexcept { fullLevel.store (on, std::memory_order_relaxed); ++revision; }

    // Performance (not undoable, not saved: playing aids) ----------------------------------
    /** Note Repeat: held pads and notes retrigger at the rate, on the host grid while the
        transport runs (else from the press; without host tempo at the sample's tempo or 120). */
    static constexpr int numRepeatRates = 8;
    [[nodiscard]] static const char* repeatRateName (int index) noexcept;
    [[nodiscard]] static double repeatRateBeats (int index) noexcept;
    void setNoteRepeat (bool on) noexcept { noteRepeat.store (on, std::memory_order_relaxed); ++revision; }
    [[nodiscard]] bool getNoteRepeat() const noexcept { return noteRepeat.load (std::memory_order_relaxed); }
    void setNoteRepeatRate (int index) noexcept { noteRepeatRate.store (juce::jlimit (0, numRepeatRates - 1, index), std::memory_order_relaxed); ++revision; }
    [[nodiscard]] int getNoteRepeatRate() const noexcept { return noteRepeatRate.load (std::memory_order_relaxed); }
    void setRepeatFallbackBpm (double bpm) noexcept { repeatFallbackBpm.store (bpm > 30.0 && bpm < 400.0 ? bpm : 120.0, std::memory_order_relaxed); }

    /** 16 Levels: the 16 pads of a bank play one cue in 16 steps of one setting. */
    enum class SixteenLevels { off, pitch, velocity, release, start };
    void setSixteenLevels (SixteenLevels mode, core::CueId cue, int bank);
    [[nodiscard]] SixteenLevels getSixteenLevels() const noexcept { return sixteenMode; }
    [[nodiscard]] core::CueId getSixteenLevelsCue() const noexcept { return sixteenCue; }
    [[nodiscard]] int getSixteenLevelsBank() const noexcept { return sixteenBank; }
    /** The value a pad (0..15) gets in a mode, for the pad labels: "-7 st", "50 %", "120 ms". */
    [[nodiscard]] static juce::String sixteenLevelsLabel (SixteenLevels mode, int pad);
    [[nodiscard]] bool getFullLevel() const noexcept { return fullLevel.load (std::memory_order_relaxed); }

    /** Pads in the GUI. Velocity 0..1. */
    void padPressed (int note, float velocity);
    void padReleased (int note);
    /** Milliseconds counter of the last note-on per note (MIDI or pad), for pad lights. */
    [[nodiscard]] juce::uint32 getLastNoteOnTime (int note) const noexcept { return lastNoteOn[static_cast<size_t> (note & 127)]; }

    /** Most recently pressed key that is still held (MIDI or pad), or -1. Clicking a cue while
        a key is held maps that key to the cue (Method B, "hold pad + click"). */
    [[nodiscard]] int getHeldNote() const noexcept { return heldNote; }

    // Status for the display (any thread) -------------------------------------------
    /** Share of the real-time budget used by processBlock, 0..1+ (smoothed, measured). */
    [[nodiscard]] float getCpuLoad() const noexcept { return cpuLoad.load (std::memory_order_relaxed); }
    [[nodiscard]] int getSoundingVoices() const noexcept { return soundingVoices.load (std::memory_order_relaxed); }
    /** Peak output level per channel since the last call (linear). Message thread. */
    [[nodiscard]] std::pair<float, float> takeOutputPeaks() noexcept
    {
        return { peakL.exchange (0.0f, std::memory_order_relaxed), peakR.exchange (0.0f, std::memory_order_relaxed) };
    }
    /** Memory held by decoded audio of all sources, in bytes. Message thread. */
    [[nodiscard]] juce::int64 getSampleMemoryBytes() const;

    juce::AudioParameterFloat* outputGain = nullptr; // dB, automatable
    juce::AudioParameterFloat* globalPitch = nullptr; // semitones, whole instrument, automatable
    juce::AudioParameterFloat* globalFine = nullptr;  // cents, automatable
    juce::AudioParameterFloat* fxTape = nullptr;      // master effects, 0..1 (filter -1..+1), automatable
    juce::AudioParameterFloat* fxCrush = nullptr;
    juce::AudioParameterFloat* fxFilter = nullptr;
    juce::AudioParameterFloat* fxSpace = nullptr;

    void setKeyMode (core::KeyMode mode);
    [[nodiscard]] core::KeyMode getKeyMode() const noexcept { return keyMode; }
    void setChromaticCue (core::CueId id);
    [[nodiscard]] core::CueId getChromaticCue() const noexcept { return chromaticCue; }
    void setLayerOnCollision (bool layer);
    [[nodiscard]] bool getLayerOnCollision() const noexcept { return layerOnCollision; }
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const noexcept { return history.canUndo(); }
    [[nodiscard]] bool canRedo() const noexcept { return history.canRedo(); }
    [[nodiscard]] const core::CueCollection& getCues() const noexcept { return cues; }
    [[nodiscard]] core::CueId getSelectedCue() const noexcept { return selectedCue; }
    void selectCue (core::CueId id) { selectedCue = id; ++revision; }

    // Playback view ---------------------------------------------------------------
    [[nodiscard]] const core::VoiceEngine& getVoices() const noexcept { return voices; }

    /** Picks up decoded assets, applies pending host state, extends waveform caches and
        frees retired assets. Called by the internal timer; public so tests can drive it. */
    void pollBackgroundWork();

    /** Incremented whenever something visible changes; the editor repaints on change. */
    [[nodiscard]] std::uint64_t getRevision() const noexcept { return revision; }

private:
    void timerCallback() override;
    void applyState (const ProjectState& state);
    void commitCueChange (core::CueCollection before, const char* description);
    void refreshStateCache();
    void rebuildInstrument();
    void finishLiveChop();
    void handleNoteEvents();
    bool takeNoteFromOthers (core::CueId keep, int note);

    struct GuiEvent
    {
        enum class Type : std::uint8_t { noteOn, noteOff, chopStart, chopStop, previewStart, previewStop, conceptStart, conceptStop } type = Type::noteOn;
        int note = 0;
        float velocity = 0.0f;
    };

    struct NoteEvent
    {
        int note = 0;
        float velocity = 0.0f;
        double chopPosition = -1.0; // exact source position of the chop voice at the note
        int channel = 0;            // MIDI channel 1..16, 0 = SampleX's own pads and keys
    };

    static constexpr int internalChannel = 0;  // never used by incoming MIDI
    static constexpr int padChannel = 1;
    static constexpr int chopNote = -2;
    static constexpr int previewNote = -3;
    static constexpr int conceptNote = -4;

    SourceManager sources;
    core::RealtimeExchange<core::InstrumentSnapshot> instrument; // message thread → audio thread
    core::VoiceEngine voices;                                    // audio thread
    core::CueCollection cues;
    core::UndoHistory<core::CueCollection> history;
    core::AssetId activeSource;
    core::CueId selectedCue;
    std::uint64_t revision = 0;
    std::optional<core::CueCollection> gestureBefore;

    core::KeyMode keyMode = core::KeyMode::slice;
    core::CueId chromaticCue;
    bool layerOnCollision = false;
    core::CueId learnTarget;
    bool chopping = false, previewing = false;
    std::atomic<bool> previewStarted { false };
    std::atomic<double> previewPlayhead { -1.0 };
    core::AssetId chopSource;
    std::vector<std::pair<double, int>> chopMarks; // position, note
    std::array<juce::uint32, 128> lastNoteOn {};
    std::array<bool, 128> held {};
    int heldNote = -1;

    core::SpscQueue<GuiEvent, 256> guiToAudio;
    core::SpscQueue<NoteEvent, 1024> audioToGui;
    std::atomic<bool> learnArmed { false }, chopArmed { false }, chopStarted { false };
    std::atomic<double> chopPlayhead { -1.0 };

    std::atomic<float> cpuLoad { 0.0f }, peakL { 0.0f }, peakR { 0.0f };
    std::atomic<int> soundingVoices { 0 };
    std::atomic<double> hostTempo { 0.0 };
    std::atomic<bool> fullLevel { false };
    std::atomic<bool> noteRepeat { false };
    std::atomic<int> noteRepeatRate { 3 }; // 1/16
    std::atomic<double> repeatFallbackBpm { 120.0 };
    struct RepeatHeld
    {
        int channel = 0, note = -1;
        float velocity = 0.0f;
        double nextTick = 0.0; // samples from the start of the current block
    };
    std::array<RepeatHeld, 32> repeatHeld {};
    struct PlayedNote { int channel = 0, note = -1; float velocity = 0.0f; } playedNote;
    SixteenLevels sixteenMode = SixteenLevels::off;
    core::CueId sixteenCue;
    int sixteenBank = 0;
    std::optional<core::SourceRange> pendingCreate;
    std::vector<std::pair<core::AssetId, int>> pendingPadLoads;
    juce::String mappingMessage;
    juce::uint32 mappingMessageTime = 0;
    void reportMapping (core::CueId id, int note, int taken);
    core::CueId createdByHold;
    HeritagePrinter heritagePrinter;
    MediaPrinter mediaPrinter;
    core::MediaDna mediaDna;
    bool mediaCompare = false;
    MasterFx masterFx;
    OutputRecorder recorder;
    std::shared_ptr<const core::InstrumentSnapshot> lastSnapshot; // message thread copy for offline bounces
    core::AudioAssetPtr conceptAsset;   // Flip Studio preview render
    struct StemJob;
    std::shared_ptr<StemJob> stemJob;
    juce::String stemMessage;
    juce::uint32 stemMessageTime = 0;
    bool stemFailed = false;
    int stemMessageSerial = 0;
    juce::Array<juce::File> lastStemFiles;
    juce::ThreadPool stemPool { juce::ThreadPoolOptions {}.withThreadName ("Stems").withNumberOfThreads (1) };
    juce::uint32 conceptEndsAt = 0;     // ms counter
    std::array<float, 4> lastSavedFx {};
    juce::SmoothedValue<float> gainSmoother { 1.0f };
    double currentSampleRate = 48000.0;
    float lastSavedOutputDb = 0.0f, lastSavedPitch = 0.0f, lastSavedFine = 0.0f;
    [[nodiscard]] bool parametersChangedSinceSave() const noexcept;

    std::mutex stateMutex;                         // guards the two members below; never used by the audio thread
    juce::MemoryBlock stateCache;                  // latest serialised state, readable from any thread
    std::optional<juce::MemoryBlock> pendingState; // state set from a non-message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXProcessor)
};

} // namespace samplex
