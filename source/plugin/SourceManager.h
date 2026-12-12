#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "AssetLoader.h"
#include "samplex/core/PeakCache.h"

#include <memory>
#include <vector>

namespace samplex
{

/** Identity of a source file, used to verify a relinked file is the same audio. */
struct SourceFingerprint
{
    juce::int64 frames = 0;   // 0 = unknown (e.g. migrated from an old state)
    double sampleRate = 0.0;
    int channels = 0;
    juce::int64 fileSize = 0;

    [[nodiscard]] bool isKnown() const noexcept { return frames > 0; }
    /** Same audio content as far as we can tell without hashing (file size may differ after re-saving). */
    [[nodiscard]] bool matchesAudio (const SourceFingerprint& o) const noexcept
    {
        return frames == o.frames && juce::approximatelyEqual (sampleRate, o.sampleRate) && channels == o.channels;
    }
};

/** Persistent reference to a source file inside the project. Slot ids are stable across
    save/load; cues reference sources by slot id. */
struct SourceRef
{
    core::AssetId id;
    juce::String path;
    SourceFingerprint fingerprint;
};

/** Owns all source slots of an instrument: their file references, decoded assets and
    waveform caches. Message thread only. Dropping a new file adds a new source and keeps
    the existing ones (existing cues stay valid). */
class SourceManager
{
public:
    enum class Status { empty, loading, ready, missing, failed };

    struct Slot
    {
        SourceRef ref;
        core::AudioAssetPtr asset;
        std::unique_ptr<core::PeakCache> peaks;
        Status status = Status::empty;
        juce::String message;       // error or warning shown to the user
        std::uint64_t loadToken = 0;
    };

    static constexpr std::size_t maxSources = 256;

    SourceManager() = default;

    /** Adds a new source for the file and starts loading it. Returns its slot id, or an
        invalid id if the source limit is reached. */
    core::AssetId addSource (const juce::File& file);

    /** Points an existing slot at a different file (missing-file recovery). */
    void relink (core::AssetId slot, const juce::File& file);

    /** Replaces all slots with saved references and starts loading them. */
    void restore (const std::vector<SourceRef>& refs);

    void clear();

    /** Processes loader results and extends waveform caches. Returns true if anything
        visible changed. */
    bool poll();

    [[nodiscard]] const Slot* find (core::AssetId slot) const noexcept;
    [[nodiscard]] std::vector<SourceRef> getRefs() const;
    [[nodiscard]] const std::vector<std::unique_ptr<Slot>>& slots() const noexcept { return slotList; }

    /** Length in source frames for cue validation (known fingerprint or loaded asset). */
    [[nodiscard]] juce::int64 lengthOf (core::AssetId slot) const noexcept;

    [[nodiscard]] AssetLoader& getLoader() noexcept { return loader; }

private:
    Slot* findMutable (core::AssetId slot) noexcept;
    void startLoad (Slot& slot);

    AssetLoader loader;
    std::vector<std::unique_ptr<Slot>> slotList;
    std::uint64_t nextSlotId = 1;
};

} // namespace samplex
