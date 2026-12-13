#pragma once

#include <juce_core/juce_core.h>

#include "samplex/core/StemSplit.h"

#include <atomic>
#include <memory>

namespace samplex
{

/** Finds and opens the installed stem model.

    The model ("spleeter-4stems.onnx", Spleeter 4 stems by Deezer, MIT) and ONNX Runtime
    (Microsoft, MIT) live in a "Stems" folder next to SampleX's other data, so the plugin
    binaries stay small and the model can be replaced (another licensed or own model with the
    same input and outputs, or a new Separator implementation). ONNX Runtime is loaded at run
    time; without it, stems are simply unavailable.

    Search order: $SAMPLEX_STEMS_DIR, then "MZO Beatz/SampleX/Stems" in the common (all users)
    and the user data folder (macOS: /Library/Application Support and ~/Library/Application
    Support; Windows: ProgramData and AppData\Roaming; Linux: /var and ~/.config). Only ever used off the audio thread. */
class StemEngine
{
public:
    struct Install
    {
        juce::File folder, model, runtime;
        [[nodiscard]] bool isValid() const { return model.existsAsFile() && runtime.existsAsFile(); }
    };

    [[nodiscard]] static Install findInstall();
    [[nodiscard]] static juce::String runtimeFileName();
    static constexpr const char* modelFileName = "spleeter-4stems.onnx";

    /** Opens the model (seconds; call on a background thread). Null with `error` set on failure. */
    [[nodiscard]] static std::unique_ptr<core::stems::Separator> open (const Install&, juce::String& error);
};

} // namespace samplex
