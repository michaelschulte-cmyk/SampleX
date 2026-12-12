#include "HeritagePrinter.h"

namespace samplex
{

HeritagePrinter::HeritagePrinter() = default;

HeritagePrinter::~HeritagePrinter()
{
    pool.removeAllJobs (true, 30'000);
}

HeritagePrinter::Key HeritagePrinter::keyFor (const core::AudioAssetPtr& source, core::SourceRange range, const core::HeritageDna& dna)
{
    return { source.get(), range, dna.rate, dna.bits, dna.quantizer, dna.inputFilter, dna.driveDb, dna.recordSemitones };
}

const HeritagePrinter::Print* HeritagePrinter::get (core::CueId cue, const core::AudioAssetPtr& source, core::SourceRange range, const core::HeritageDna& dna)
{
    if (source == nullptr || ! source->isComplete() || range.isEmpty())
        return nullptr;

    const auto key = keyFor (source, range, dna);
    auto& entry = entries[cue.value];

    if (entry.token != 0 && entry.key == key)
        return entry.ready ? &entry.print : nullptr; // ready, or already rendering this version

    entry.key = key;
    entry.ready = false;
    entry.print = {};
    entry.token = nextToken++;

    const auto token = entry.token;
    entry.latest->store (token);
    const auto latest = entry.latest;
    const auto printId = core::AssetId { nextPrintId.fetch_add (1) };
    ++running;

    pool.addJob ([this, cue, token, latest, printId, source, range, dna]
    {
        if (latest->load() != token)
        {
            --running; // superseded before it started (e.g. during a knob drag)
            return;
        }

        auto result = core::heritage::render (*source, range, dna, printId);
        {
            std::scoped_lock lock (finishedMutex);
            finished.push_back ({ cue.value, token, { std::move (result.asset), result.framesPerSourceFrame } });
        }
        --running;
    });

    return nullptr;
}

bool HeritagePrinter::poll()
{
    std::vector<Finished> done;
    {
        std::scoped_lock lock (finishedMutex);
        done.swap (finished);
    }

    bool any = false;

    for (auto& f : done)
        if (auto it = entries.find (f.cue); it != entries.end() && it->second.token == f.token)
        {
            it->second.print = std::move (f.print);
            it->second.ready = true;
            any = true;
        }

    return any;
}

void HeritagePrinter::retain (const std::vector<core::CueId>& inUse)
{
    for (auto it = entries.begin(); it != entries.end();)
    {
        const bool keep = std::any_of (inUse.begin(), inUse.end(), [&] (core::CueId c) { return c.value == it->first; });
        it = keep ? std::next (it) : entries.erase (it);
    }
}

bool HeritagePrinter::isRendering (core::CueId cue) const
{
    const auto it = entries.find (cue.value);
    return it != entries.end() && it->second.token != 0 && ! it->second.ready;
}

bool HeritagePrinter::isBusy() const
{
    if (running.load() > 0)
        return true;
    std::scoped_lock lock (finishedMutex);
    return ! finished.empty();
}

} // namespace samplex
