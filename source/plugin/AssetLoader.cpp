#include "AssetLoader.h"

namespace samplex
{

class AssetLoader::DecodeJob final : public juce::ThreadPoolJob
{
public:
    DecodeJob (AssetLoader& o, juce::File f, core::AssetId id, std::uint64_t gen)
        : ThreadPoolJob ("SampleX decode"), owner (o), file (std::move (f)), assetId (id), generation (gen) {}

    JobStatus runJob() override
    {
        std::unique_ptr<juce::AudioFormatReader> reader (owner.formats.createReaderFor (file));

        if (reader == nullptr)
        {
            owner.setFailed (generation, file.existsAsFile() ? "Unsupported or damaged audio file: " + file.getFileName()
                                                 : "File not found: " + file.getFullPathName());
            return jobHasFinished;
        }

        const auto length = reader->lengthInSamples;
        const auto rate = reader->sampleRate;
        const auto srcChannels = static_cast<int> (reader->numChannels);

        if (length <= 0 || srcChannels <= 0 || ! (rate >= 1000.0 && rate <= 768'000.0))
        {
            owner.setFailed (generation, "Invalid audio metadata in " + file.getFileName());
            return jobHasFinished;
        }

        const int channels = juce::jmin (srcChannels, maxChannels);

        if (length > maxBytesInMemory / (static_cast<juce::int64> (channels) * static_cast<juce::int64> (sizeof (float))))
        {
            owner.setFailed (generation, "File is too large to load into memory (disk streaming is planned): " + file.getFileName());
            return jobHasFinished;
        }

        core::AudioAssetPtr asset;

        try
        {
            asset = std::make_shared<core::AudioAsset> (assetId, channels, length, rate,
                                                        file.getFullPathName().toStdString());
        }
        catch (const std::bad_alloc&)
        {
            owner.setFailed (generation, "Not enough memory to load " + file.getFileName());
            return jobHasFinished;
        }

        owner.setPending (generation, asset); // playable while decoding continues

        // JUCE's reader expects a destination for every requested channel. Extra source
        // channels beyond maxChannels are ignored (documented limitation).
        std::vector<float*> dest (static_cast<size_t> (channels));

        for (juce::int64 pos = 0; pos < length; pos += chunkFrames)
        {
            if (shouldExit())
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
                owner.setFailed (generation, "Read error while decoding " + file.getFileName());
                return jobHasFinished;
            }

            asset->publishFrames (pos + n);
        }

        if (owner.generation.load() == generation)
            owner.status = Status::done;
        return jobHasFinished;
    }

private:
    AssetLoader& owner;
    juce::File file;
    core::AssetId assetId;
    std::uint64_t generation;
};

AssetLoader::AssetLoader()
{
    formats.registerBasicFormats();
}

AssetLoader::~AssetLoader()
{
    pool.removeAllJobs (true, -1);
}

void AssetLoader::load (const juce::File& file)
{
    cancel();
    ++generation; // results of older jobs are ignored from now on

    {
        std::scoped_lock lock (mutex);
        error.clear();
        pending.reset();
    }

    status = Status::loading;
    pool.addJob (new DecodeJob (*this, file, core::AssetId { nextAssetId++ }, generation.load()), true);
}

void AssetLoader::cancel()
{
    pool.removeAllJobs (true, 0); // signals running jobs; they stop at the next chunk
}

core::AudioAssetPtr AssetLoader::takePendingAsset()
{
    std::scoped_lock lock (mutex);
    return std::exchange (pending, nullptr);
}

juce::String AssetLoader::getError() const
{
    std::scoped_lock lock (mutex);
    return error;
}

bool AssetLoader::isSupportedFile (const juce::File& file) const
{
    return file.existsAsFile() && formats.findFormatForFileExtension (file.getFileExtension()) != nullptr;
}

juce::String AssetLoader::getSupportedWildcard() const
{
    return formats.getWildcardForAllFormats();
}

void AssetLoader::setPending (std::uint64_t gen, core::AudioAssetPtr asset)
{
    std::scoped_lock lock (mutex);

    if (generation.load() == gen)
        pending = std::move (asset);
}

void AssetLoader::setFailed (std::uint64_t gen, const juce::String& message)
{
    std::scoped_lock lock (mutex);

    if (generation.load() != gen)
        return;

    error = message;
    status = Status::failed;
}

} // namespace samplex
