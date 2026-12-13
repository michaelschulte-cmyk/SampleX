#include "StemEngine.h"

#include "onnxruntime_c_api.h"

namespace samplex
{

namespace
{
    /** One ONNX session with Spleeter's layout: "mix" [1, 2, T, F] in, one output per stem. */
    class OnnxMaskNetwork final : public core::stems::MaskNetwork
    {
    public:
        OnnxMaskNetwork (std::unique_ptr<juce::DynamicLibrary> library, const OrtApi* ortApi, std::vector<std::string> outputNames)
            : lib (std::move (library)), api (ortApi), outputs (std::move (outputNames))
        {
        }

        ~OnnxMaskNetwork() override
        {
            if (api == nullptr)
                return;
            if (session != nullptr) api->ReleaseSession (session);
            if (memory != nullptr) api->ReleaseMemoryInfo (memory);
            if (env != nullptr) api->ReleaseEnv (env);
        }

        bool check (OrtStatus* status)
        {
            if (status == nullptr)
                return true;
            lastError = api->GetErrorMessage (status);
            api->ReleaseStatus (status);
            return false;
        }

        bool load (const juce::File& model)
        {
            OrtSessionOptions* options = nullptr;
            const int threads = juce::jmax (1, juce::SystemStats::getNumCpus() - 1);
            bool ok = check (api->CreateEnv (ORT_LOGGING_LEVEL_WARNING, "SampleX", &env))
                   && check (api->CreateSessionOptions (&options))
                   && check (api->SetIntraOpNumThreads (options, threads))
                   && check (api->SetSessionGraphOptimizationLevel (options, ORT_ENABLE_ALL));
            if (ok)
            {
               #if JUCE_WINDOWS
                const auto path = model.getFullPathName().toWideCharPointer();
               #else
                const auto path = model.getFullPathName().toRawUTF8();
               #endif
                ok = check (api->CreateSession (env, path, options, &session));
            }
            if (options != nullptr)
                api->ReleaseSessionOptions (options);
            return ok && check (api->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &memory));
        }

        [[nodiscard]] int numStems() const override { return static_cast<int> (outputs.size()); }
        [[nodiscard]] std::string error() const override { return lastError; }

        bool run (const std::vector<float>& input, int batch, int frames, int bins, std::vector<std::vector<float>>& result) override
        {
            const std::int64_t shape[] = { batch, 2, frames, bins };
            const auto count = static_cast<size_t> (batch) * 2 * static_cast<size_t> (frames) * static_cast<size_t> (bins);
            if (input.size() < count)
                return false;
            OrtValue* in = nullptr;
            if (! check (api->CreateTensorWithDataAsOrtValue (memory, const_cast<float*> (input.data()), count * sizeof (float),
                                                              shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in)))
                return false;

            const char* inputNames[] = { "mix" };
            std::vector<const char*> names;
            for (const auto& n : outputs)
                names.push_back (n.c_str());
            std::vector<OrtValue*> out (outputs.size(), nullptr);
            const bool ok = check (api->Run (session, nullptr, inputNames, &in, 1, names.data(), names.size(), out.data()));
            api->ReleaseValue (in);

            result.resize (outputs.size());
            bool copied = ok;
            for (size_t k = 0; k < out.size(); ++k)
            {
                if (out[k] == nullptr)
                    continue;
                float* data = nullptr;
                if (copied && check (api->GetTensorMutableData (out[k], reinterpret_cast<void**> (&data))) && data != nullptr)
                    result[k].assign (data, data + count);
                else
                    copied = false;
                api->ReleaseValue (out[k]);
            }
            return copied;
        }

    private:
        std::unique_ptr<juce::DynamicLibrary> lib; // first member: unloaded last
        const OrtApi* api = nullptr;
        std::vector<std::string> outputs;
        OrtEnv* env = nullptr;
        OrtSession* session = nullptr;
        OrtMemoryInfo* memory = nullptr;
        std::string lastError;
    };
}

juce::String StemEngine::runtimeFileName()
{
   #if JUCE_WINDOWS
    return "onnxruntime.dll";
   #elif JUCE_MAC
    return "libonnxruntime.dylib";
   #else
    return "libonnxruntime.so";
   #endif
}

StemEngine::Install StemEngine::findInstall()
{
    juce::Array<juce::File> folders;
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_STEMS_DIR", {}); env.isNotEmpty())
        folders.add (juce::File (env));
    for (const auto where : { juce::File::commonApplicationDataDirectory, juce::File::userApplicationDataDirectory })
    {
        auto base = juce::File::getSpecialLocation (where);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support"); // /Library/Application Support, ~/Library/Application Support
       #endif
        folders.add (base.getChildFile ("MZO Beatz").getChildFile ("SampleX").getChildFile ("Stems"));
    }

    for (const auto& f : folders)
    {
        Install i { f, f.getChildFile (modelFileName), f.getChildFile (runtimeFileName()) };
        if (i.isValid())
            return i;
    }
    return { folders.getLast(), {}, {} };
}

std::unique_ptr<core::stems::Separator> StemEngine::open (const Install& install, juce::String& error)
{
    if (! install.isValid())
    {
        error = "Stem model not installed (" + juce::String (modelFileName) + " and " + runtimeFileName() + " in " + install.folder.getFullPathName() + ")";
        return nullptr;
    }

    auto lib = std::make_unique<juce::DynamicLibrary>();
    if (! lib->open (install.runtime.getFullPathName()))
    {
        error = "ONNX Runtime could not be loaded: " + install.runtime.getFullPathName();
        return nullptr;
    }
    using GetApiBase = const OrtApiBase* (ORT_API_CALL*) ();
    const auto getBase = reinterpret_cast<GetApiBase> (lib->getFunction ("OrtGetApiBase"));
    const OrtApi* api = getBase != nullptr && getBase() != nullptr ? getBase()->GetApi (ORT_API_VERSION) : nullptr;
    if (api == nullptr)
    {
        error = "ONNX Runtime is too old or damaged (needs API " + juce::String (ORT_API_VERSION) + ")";
        return nullptr;
    }

    std::vector<std::string> stems { "vocals", "drums", "bass", "other" };
    auto net = std::make_unique<OnnxMaskNetwork> (std::move (lib), api, stems);
    if (! net->load (install.model))
    {
        error = "Stem model could not be opened: " + juce::String (net->error());
        return nullptr;
    }
    return std::make_unique<core::stems::SpectralMaskSeparator> ("Spleeter 4 stems (Deezer, MIT)", stems, std::move (net));
}

} // namespace samplex
