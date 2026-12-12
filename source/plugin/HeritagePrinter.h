#pragma once

#include <juce_core/juce_core.h>

#include "samplex/core/Heritage.h"

#include <map>
#include <mutex>

namespace samplex
{

/** Renders and caches Heritage prints (the record stage) per cue, on a background thread.
    Message thread only, except the worker. A cue whose print is not ready yet plays dry. */
class HeritagePrinter
{
public:
    HeritagePrinter();
    ~HeritagePrinter();

    struct Print
    {
        core::AudioAssetPtr asset;
        double framesPerSourceFrame = 1.0;
    };

    /** The print for this cue if it is ready and matches the inputs; otherwise schedules a
        render (once per change) and returns nullptr. */
    const Print* get (core::CueId, const core::AudioAssetPtr& source, core::SourceRange, const core::HeritageDna&);

    /** Takes finished renders. True when at least one arrived (rebuild the instrument). */
    bool poll();

    /** Forgets cues that no longer exist or no longer use Heritage. */
    void retain (const std::vector<core::CueId>& inUse);

    [[nodiscard]] bool isRendering (core::CueId) const;
    [[nodiscard]] bool isBusy() const;

private:
    struct Key
    {
        const core::AudioAsset* source = nullptr;
        core::SourceRange range;
        double rate = 0.0;
        int bits = 0;
        core::HeritageQuantizer quantizer {};
        core::HeritageInputFilter inputFilter {};
        float driveDb = 0.0f, recordSemitones = 0.0f;
        friend bool operator== (const Key&, const Key&) = default;
    };

    struct Entry
    {
        Key key;
        Print print;
        bool ready = false;
        std::uint64_t token = 0;
        std::shared_ptr<std::atomic<std::uint64_t>> latest = std::make_shared<std::atomic<std::uint64_t>> (0);
    };

    struct Finished
    {
        std::uint64_t cue = 0, token = 0;
        Print print;
    };

    static Key keyFor (const core::AudioAssetPtr&, core::SourceRange, const core::HeritageDna&);

    std::map<std::uint64_t, Entry> entries;
    std::uint64_t nextToken = 1;
    std::atomic<std::uint64_t> nextPrintId { (1ull << 62) };

    mutable std::mutex finishedMutex;
    std::vector<Finished> finished;
    std::atomic<int> running { 0 };
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Heritage print").withNumberOfThreads (1) };
};

} // namespace samplex
