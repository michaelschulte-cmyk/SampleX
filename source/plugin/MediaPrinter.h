#pragma once

#include <juce_core/juce_core.h>

#include "samplex/core/SourceDna.h"

#include <map>
#include <mutex>

namespace samplex
{

/** Renders and caches the Source DNA print (virtual recording medium) of each source, on a
    background thread. Message thread only, except the worker. A source whose print is not
    ready yet plays the original. */
class MediaPrinter
{
public:
    MediaPrinter() = default;
    ~MediaPrinter();

    /** The print for this source if it is ready and matches the settings; otherwise schedules
        a render (once per change, an older render is cancelled) and returns nullptr. */
    core::AudioAssetPtr get (core::AssetId source, const core::AudioAssetPtr& asset, const core::MediaDna&);

    /** Takes finished renders. True when at least one arrived (rebuild the instrument). */
    bool poll();

    /** Forgets sources that are gone. */
    void retain (const std::vector<core::AssetId>& inUse);

    [[nodiscard]] bool isBusy() const noexcept { return running.load() > 0; }

private:
    struct Entry
    {
        const core::AudioAsset* asset = nullptr;
        core::MediaDna dna;
        core::AudioAssetPtr print;
        bool ready = false;
        std::uint64_t token = 0;
        std::shared_ptr<std::atomic<bool>> cancel;
    };

    struct Finished
    {
        std::uint64_t source = 0, token = 0;
        core::AudioAssetPtr print;
    };

    std::map<std::uint64_t, Entry> entries;
    std::uint64_t nextToken = 1;
    std::atomic<std::uint64_t> nextPrintId { (1ull << 61) };

    std::mutex finishedMutex;
    std::vector<Finished> finished;
    std::atomic<int> running { 0 };
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName ("Source DNA").withNumberOfThreads (1) };
};

} // namespace samplex
