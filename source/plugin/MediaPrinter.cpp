#include "MediaPrinter.h"

namespace samplex
{

MediaPrinter::~MediaPrinter()
{
    for (auto& [id, e] : entries)
        if (e.cancel != nullptr)
            e.cancel->store (true);

    pool.removeAllJobs (true, 30'000);
}

core::AudioAssetPtr MediaPrinter::get (core::AssetId source, const core::AudioAssetPtr& asset, const core::MediaDna& dna)
{
    if (asset == nullptr || ! asset->isComplete() || ! dna.isActive())
        return nullptr;

    auto& e = entries[source.value];

    if (e.token != 0 && e.asset == asset.get() && e.dna == dna)
        return e.ready ? e.print : nullptr;

    if (e.cancel != nullptr)
        e.cancel->store (true); // a newer setting replaces the running render

    e.asset = asset.get();
    e.dna = dna;
    e.ready = false;
    e.print = nullptr;
    e.token = nextToken++;
    e.cancel = std::make_shared<std::atomic<bool>> (false);

    const auto token = e.token;
    const auto cancel = e.cancel;
    const auto printId = core::AssetId { nextPrintId.fetch_add (1) };
    ++running;

    pool.addJob ([this, source, token, cancel, printId, asset, dna]
    {
        if (! cancel->load())
        {
            auto print = core::media::render (*asset, dna, printId, cancel.get());

            if (print != nullptr && ! cancel->load())
            {
                std::scoped_lock lock (finishedMutex);
                finished.push_back ({ source.value, token, std::move (print) });
            }
        }

        --running;
    });

    return nullptr;
}

bool MediaPrinter::poll()
{
    std::vector<Finished> done;
    {
        std::scoped_lock lock (finishedMutex);
        done.swap (finished);
    }

    bool any = false;

    for (auto& f : done)
        if (auto it = entries.find (f.source); it != entries.end() && it->second.token == f.token)
        {
            it->second.print = std::move (f.print);
            it->second.ready = true;
            any = true;
        }

    return any;
}

void MediaPrinter::retain (const std::vector<core::AssetId>& inUse)
{
    for (auto it = entries.begin(); it != entries.end();)
    {
        const bool used = std::any_of (inUse.begin(), inUse.end(), [&] (core::AssetId id) { return id.value == it->first; });

        if (used)
        {
            ++it;
            continue;
        }

        if (it->second.cancel != nullptr)
            it->second.cancel->store (true);

        it = entries.erase (it);
    }
}

} // namespace samplex
