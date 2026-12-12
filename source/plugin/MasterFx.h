#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

namespace samplex
{

/** Master effects after all voices (bottom row of the GUI). Each amount is 0 = bypassed
    exactly. Real-time safe after prepare(): no allocation, no locks.
    - Tape saturation: soft clipping (tanh), blended in by the amount.
    - Bit crush: 16 down to 4 bits plus sample-and-hold rate reduction (aliasing on purpose).
    - Filter: one knob, left = low-pass (20 kHz to 200 Hz), right = high-pass (20 Hz to 5 kHz).
    - Space: JUCE's Freeverb-style reverb, amount = wet level. */
class MasterFx
{
public:
    struct Settings
    {
        float tape = 0.0f;    // 0 .. 1
        float crush = 0.0f;   // 0 .. 1
        float filter = 0.0f;  // -1 .. +1
        float space = 0.0f;   // 0 .. 1
    };

    void prepare (double sampleRate, int maxBlock);
    void reset();
    void process (juce::AudioBuffer<float>&, int numChannels, int numSamples, const Settings&) noexcept;

    [[nodiscard]] static float lowpassCutoffFor (float filter) noexcept { return 20000.0f * std::pow (200.0f / 20000.0f, -filter); }
    [[nodiscard]] static float highpassCutoffFor (float filter) noexcept { return 20.0f * std::pow (5000.0f / 20.0f, filter); }

private:
    double rate = 48000.0;
    juce::SmoothedValue<float> tape, crush, space;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::Reverb reverb;
    float held[2] {};
    int holdCounter = 0;
    int filterMode = 0; // 0 off, -1 low-pass, +1 high-pass
};

} // namespace samplex
