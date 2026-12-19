#include "StemEngine.h"

#include "samplex/core/StemUNet.h"

namespace samplex
{

namespace
{
    juce::Array<juce::File> candidateFolders()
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
        return folders;
    }
}

juce::StringArray StemEngine::searchedFolders()
{
    juce::StringArray s;
    for (const auto& f : candidateFolders())
        s.add (f.getFullPathName());
    return s;
}

StemEngine::Install StemEngine::findInstall()
{
    const auto folders = candidateFolders();
    for (const auto& f : folders)
    {
        Install i { f, f.getChildFile (modelFileName) };
        if (i.isValid())
            return i;
    }
    return { folders.getFirst(), {} };
}

std::unique_ptr<core::stems::Separator> StemEngine::open (const Install& install, juce::String& error)
{
    if (! install.isValid())
    {
        error = "Stem model not installed: " + juce::String (modelFileName) + " not found in "
              + searchedFolders().joinIntoString (" or ");
        return nullptr;
    }

    std::string why;
    auto net = core::stems::UNetMaskNetwork::load (install.model.getFullPathName().toStdString(), why);
    if (net == nullptr)
    {
        error = "Stem model could not be read: " + juce::String (why);
        return nullptr;
    }
    auto names = net->stemNames();
    return std::make_unique<core::stems::SpectralMaskSeparator> ("Spleeter 4 stems (Deezer, MIT)", names, std::move (net));
}

} // namespace samplex
