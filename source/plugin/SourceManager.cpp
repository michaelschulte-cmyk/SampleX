#include "SourceManager.h"

namespace samplex
{

core::AssetId SourceManager::addSource (const juce::File& file)
{
    if (slotList.size() >= maxSources)
        return {}; // bounded resource use; the caller reports the limit

    auto slot = std::make_unique<Slot>();
    slot->ref.id = core::AssetId { nextSlotId++ };
    slot->ref.path = file.getFullPathName();
    startLoad (*slot);
    const auto id = slot->ref.id;
    slotList.push_back (std::move (slot));
    return id;
}

void SourceManager::relink (core::AssetId id, const juce::File& file)
{
    if (auto* slot = findMutable (id))
    {
        slot->ref.path = file.getFullPathName();
        startLoad (*slot);
    }
}

void SourceManager::restore (const std::vector<SourceRef>& refs)
{
    clear();

    for (const auto& ref : refs)
    {
        if (slotList.size() >= maxSources)
            break;

        auto slot = std::make_unique<Slot>();
        slot->ref = ref;
        nextSlotId = std::max (nextSlotId, ref.id.value + 1);
        startLoad (*slot);
        slotList.push_back (std::move (slot));
    }
}

void SourceManager::clear()
{
    loader.cancelAll();
    slotList.clear();
}

void SourceManager::startLoad (Slot& slot)
{
    slot.asset.reset();
    slot.peaks.reset();
    slot.message.clear();
    slot.status = Status::loading;

    const juce::File file (slot.ref.path);

    if (! juce::File::isAbsolutePath (slot.ref.path) || ! file.existsAsFile())
    {
        slot.status = Status::missing;
        slot.message = "File not found: " + slot.ref.path;
        return;
    }

    slot.loadToken = loader.load (slot.ref.id, file);
}

bool SourceManager::poll()
{
    bool changed = false;

    for (auto& e : loader.takeEvents())
    {
        auto* slot = findMutable (e.slot);

        if (slot == nullptr || e.token != slot->loadToken)
            continue; // outdated result of a cancelled or replaced load

        changed = true;

        if (e.asset == nullptr)
        {
            slot->status = Status::failed;
            slot->message = e.error;
            continue;
        }

        const SourceFingerprint loaded { e.asset->lengthInFrames(), e.asset->sampleRate(), e.asset->numChannels(), e.fileSize };

        if (slot->ref.fingerprint.isKnown() && ! slot->ref.fingerprint.matchesAudio (loaded))
            slot->message = "Warning: this file differs from the original (length, sample rate or channels). "
                            "Cue positions may no longer match.";

        slot->ref.fingerprint = loaded;
        slot->asset = e.asset;
        slot->peaks = std::make_unique<core::PeakCache> (*e.asset);
        slot->status = Status::loading;
    }

    for (auto& slot : slotList)
    {
        if (slot->peaks != nullptr && slot->peaks->update())
            changed = true;

        if (slot->status == Status::loading && slot->asset != nullptr && slot->asset->isComplete())
        {
            slot->status = Status::ready;
            changed = true;
        }
    }

    return changed;
}

const SourceManager::Slot* SourceManager::find (core::AssetId id) const noexcept
{
    for (const auto& s : slotList)
        if (s->ref.id == id)
            return s.get();

    return nullptr;
}

SourceManager::Slot* SourceManager::findMutable (core::AssetId id) noexcept
{
    return const_cast<Slot*> (std::as_const (*this).find (id));
}

std::vector<SourceRef> SourceManager::getRefs() const
{
    std::vector<SourceRef> refs;

    for (const auto& s : slotList)
        refs.push_back (s->ref);

    return refs;
}

juce::int64 SourceManager::lengthOf (core::AssetId id) const noexcept
{
    if (const auto* s = find (id))
    {
        if (s->asset != nullptr)
            return s->asset->lengthInFrames();

        return s->ref.fingerprint.frames;
    }

    return 0;
}

} // namespace samplex
