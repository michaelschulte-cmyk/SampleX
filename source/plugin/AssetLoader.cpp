#include "AssetLoader.h"

namespace samplex
{

class AssetLoader::DecodeJob final : public juce::ThreadPoolJob
{
public:
    DecodeJob (AssetLoader& o, juce::File f, core::AssetId s, core::AssetId id, std::shared_ptr<std::atomic<bool>> c)
        : ThreadPoolJob ("SampleX decode"), owner (o), file (std::move (f)), slot (s), assetId (id), cancelled (std::move (c)) {}

    JobStatus runJob() override
    {
        auto fail = [this] (const juce::String& msg)
        {
            if (! cancelled->load())
                owner.post ({ slot, nullptr, msg, 0, assetId.value });
            return jobHasFinished;
        };

        std::unique_ptr<juce::AudioFormatReader> reader (owner.formats.createReaderFor (file));

        if (reader == nullptr)
            return fail (file.existsAsFile() ? "Unsupported or damaged audio file: " + file.getFileName()
                                             : "File not found: " + file.getFullPathName());

        const auto length = reader->lengthInSamples;
        const auto rate = reader->sampleRate;
        const auto srcChannels = static_cast<int> (reader->numChannels);

        if (length <= 0 || srcChannels <= 0 || ! (rate >= 1000.0 && rate <= 768'000.0))
            return fail ("Invalid audio metadata in " + file.getFileName());

        const int channels = juce::jmin (srcChannels, maxChannels);

        if (length > maxBytesInMemory / (static_cast<juce::int64> (channels) * static_cast<juce::int64> (sizeof (float))))
            return fail ("File is too large to load into memory (disk streaming is planned): " + file.getFileName());

        core::AudioAssetPtr asset;

        try
        {
            asset = std::make_shared<core::AudioAsset> (assetId, channels, length, rate, file.getFullPathName().toStdString());
        }
        catch (const std::bad_alloc&)
        {
            return fail ("Not enough memory to load " + file.getFileName());
        }

        if (cancelled->load())
            return jobHasFinished;

        owner.post ({ slot, asset, {}, file.getSize(), assetId.value }); // playable while decoding continues

        // Extra source channels beyond maxChannels are ignored (documented limitation).
        std::vector<float*> dest (static_cast<size_t> (channels));

        for (juce::int64 pos = 0; pos < length; pos += chunkFrames)
        {
            if (shouldExit() || cancelled->load())
            {
                asset->markFailed();
                return jobHasFinished;
            }

            const auto n = static_cast<int> (juce::jmin<juce::int64> (chunkFrames, length - pos));

            for (int ch = 0; ch < channels; ++ch)
                dest[static_cast<size_t> (ch)] = asset->writePointer (ch) + pos;

            if (! reader->read (dest.data(), channels, pos, n))
            {
                asset->markFailed();
                return fail ("Read error while decoding " + file.getFileName());
            }

            asset->publishFrames (pos + n);
        }

        return jobHasFinished;
    }

private:
    AssetLoader& owner;
    juce::File file;
    core::AssetId slot, assetId;
    std::shared_ptr<std::atomic<bool>> cancelled;
};

AssetLoader::AssetLoader()
{
    formats.registerBasicFormats();
}

AssetLoader::~AssetLoader()
{
    cancelAll();
    pool.removeAllJobs (true, -1);
}

std::uint64_t AssetLoader::load (core::AssetId slot, const juce::File& file)
{
    cancel (slot);
    auto flag = std::make_shared<std::atomic<bool>> (false);
    cancelFlags[slot.value] = flag;
    const core::AssetId assetId { nextAssetId++ };
    pool.addJob (new DecodeJob (*this, file, slot, assetId, flag), true);
    return assetId.value;
}

void AssetLoader::cancel (core::AssetId slot)
{
    if (auto it = cancelFlags.find (slot.value); it != cancelFlags.end())
    {
        it->second->store (true);
        cancelFlags.erase (it);
    }
}

void AssetLoader::cancelAll()
{
    for (auto& [id, flag] : cancelFlags)
        flag->store (true);

    cancelFlags.clear();
}

std::vector<AssetLoader::Event> AssetLoader::takeEvents()
{
    std::scoped_lock lock (mutex);
    return std::exchange (events, {});
}

bool AssetLoader::isSupportedFile (const juce::File& file) const
{
    return file.existsAsFile() && formats.findFormatForFileExtension (file.getFileExtension()) != nullptr;
}

juce::String AssetLoader::getSupportedWildcard() const
{
    return formats.getWildcardForAllFormats();
}

void AssetLoader::post (Event e)
{
    std::scoped_lock lock (mutex);
    events.push_back (std::move (e));
}

} // namespace samplex
