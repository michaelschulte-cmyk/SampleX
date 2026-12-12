#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "SourceManager.h"
#include "StateSerializer.h"
#include "samplex/core/Cue.h"
#include "samplex/core/VoiceEngine.h"
#include "samplex/core/RealtimeExchange.h"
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

    /** Groups continuous edits (a knob drag) into one undo step: changes between begin and
        end are heard immediately but committed once, at the end. */
    void beginCueEditGesture();
    void endCueEditGesture();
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

    SourceManager sources;
    core::RealtimeExchange<core::InstrumentSnapshot> instrument; // message thread → audio thread
    core::VoiceEngine voices;                                    // audio thread
    core::CueCollection cues;
    core::UndoHistory<core::CueCollection> history;
    core::AssetId activeSource;
    core::CueId selectedCue;
    std::uint64_t revision = 0;
    std::optional<core::CueCollection> gestureBefore;

    std::mutex stateMutex;                         // guards the two members below; never used by the audio thread
    juce::MemoryBlock stateCache;                  // latest serialised state, readable from any thread
    std::optional<juce::MemoryBlock> pendingState; // state set from a non-message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleXProcessor)
};

} // namespace samplex
