#pragma once

#include <juce_core/juce_core.h>

#include "samplex/core/StemSplit.h"

#include <memory>

namespace samplex
{

/** Finds and opens the installed stem model.

    The weights ("spleeter-4stems.sxunet", Spleeter 4 stems by Deezer, MIT, exported by
    tools/stems/export_spleeter_sxunet.py) live in a "Stems" folder next to SampleX's other data,
    so the plugin binaries stay small. The network itself runs inside SampleX
    (core::stems::UNetMaskNetwork): no external runtime, any CPU, any supported OS. The model
    stays exchangeable behind core::stems::Separator.

    Search order: $SAMPLEX_STEMS_DIR, then "MZO Beatz/SampleX/Stems" in the common (all users)
    and the user data folder (macOS: /Library/Application Support and ~/Library/Application
    Support; Windows: ProgramData and AppData\Roaming; Linux: /var and ~/.config). Only ever used
    off the audio thread. */
class StemEngine
{
public:
    struct Install
    {
        juce::File folder, model;
        [[nodiscard]] bool isValid() const { return model.existsAsFile(); }
    };

    [[nodiscard]] static Install findInstall();
    [[nodiscard]] static juce::StringArray searchedFolders();
    static constexpr const char* modelFileName = "spleeter-4stems.sxunet";

    /** Reads the weights (about a second; call on a background thread). Null with `error` set. */
    [[nodiscard]] static std::unique_ptr<core::stems::Separator> open (const Install&, juce::String& error);
};

} // namespace samplex
