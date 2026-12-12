#pragma once

#include "samplex/core/AudioAsset.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace samplex::core
{

/** Minimal polyphonic player for Phase 3: every MIDI note plays the whole loaded source
    from its start at original pitch (gate behaviour: note-off releases).

    This is a stop-gap so a dropped sample is playable immediately. It is replaced by the
    cue-based voice engine in Phase 5. Known limitations (documented in KNOWN_LIMITATIONS.md):
    linear interpolation for sample-rate conversion, simple voice stealing.

    Real-time safe: no allocation, no locks, no I/O. */
class PreviewSampler
{
public:
    static constexpr int maxVoices = 16;

    PreviewSampler() noexcept
    {
        for (auto& p : publishedPositions)
            p.store (-1.0, std::memory_order_relaxed);
    }

    void prepare (double outputSampleRate) noexcept;

    void noteOn (int note, float velocity) noexcept;
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept;

    /** Adds the playing voices into the output (which the caller has cleared). */
    void render (const AudioAsset* asset, float* const* output, int numOutputChannels, int numSamples) noexcept;

    [[nodiscard]] int numActiveVoices() const noexcept;

    /** Source position (in source frames) of each voice after the last render, or -1 if idle.
        Safe to call from any thread; used to draw playback cursors. */
    [[nodiscard]] double getPublishedPosition (int voiceIndex) const noexcept
    {
        return publishedPositions[static_cast<size_t> (voiceIndex)].load (std::memory_order_relaxed);
    }

private:
    struct Voice
    {
        bool active = false;
        bool releasing = false;
        int note = -1;
        double position = 0.0;
        float velocity = 0.0f;
        float envelope = 0.0f;
        std::uint64_t age = 0;
    };

    Voice* findFreeVoice() noexcept;

    std::array<Voice, maxVoices> voices {};
    std::array<std::atomic<double>, maxVoices> publishedPositions {};
    double outputRate = 44100.0;
    float attackStep = 1.0f;
    float releaseStep = 1.0f;
    std::uint64_t ageCounter = 0;
};

} // namespace samplex::core
