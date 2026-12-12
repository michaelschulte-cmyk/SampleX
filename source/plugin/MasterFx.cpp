#include "MasterFx.h"

namespace samplex
{

void MasterFx::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    for (auto* s : { &tape, &crush, &space })
        s->reset (sampleRate, 0.03);
    filter.prepare ({ sampleRate, static_cast<juce::uint32> (juce::jmax (1, maxBlock)), 2 });
    filter.setResonance (0.7071f);
    reverb.setSampleRate (sampleRate);
    reset();
}

void MasterFx::reset()
{
    filter.reset();
    reverb.reset();
    held[0] = held[1] = 0.0f;
    holdCounter = 0;
    filterMode = 0;
}

void MasterFx::process (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples, const Settings& s) noexcept
{
    numChannels = juce::jmin (numChannels, 2, buffer.getNumChannels());
    tape.setTargetValue (juce::jlimit (0.0f, 1.0f, s.tape));
    crush.setTargetValue (juce::jlimit (0.0f, 1.0f, s.crush));
    space.setTargetValue (juce::jlimit (0.0f, 1.0f, s.space));
    auto* const* ch = buffer.getArrayOfWritePointers();

    // Tape saturation and bit crush, per sample.
    if (tape.isSmoothing() || tape.getTargetValue() > 0.0f || crush.isSmoothing() || crush.getTargetValue() > 0.0f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float t = tape.getNextValue();
            const float c = crush.getNextValue();
            const float k = 1.0f + 5.0f * t;
            const float norm = 1.0f / std::tanh (k);
            const int holdLength = 1 + juce::roundToInt (c * c * 15.0f);
            const float steps = std::pow (2.0f, 15.0f - 12.0f * c);
            const bool sampleNow = holdCounter <= 0;
            holdCounter = sampleNow ? holdLength - 1 : holdCounter - 1;

            for (int n = 0; n < numChannels; ++n)
            {
                float x = ch[n][i];
                if (t > 0.0f)
                    x = (1.0f - t) * x + t * std::tanh (k * x) * norm;
                if (c > 0.0f)
                {
                    if (sampleNow)
                        held[n] = std::round (juce::jlimit (-1.0f, 1.0f, x) * steps) / steps;
                    x = held[n];
                }
                ch[n][i] = x;
            }
        }
    }
    else
    {
        holdCounter = 0;
    }

    // Filter: low-pass left, high-pass right, off in the middle.
    const int mode = s.filter < -0.02f ? -1 : s.filter > 0.02f ? 1 : 0;
    if (mode != filterMode)
    {
        filter.reset();
        filterMode = mode;
    }
    if (mode != 0)
    {
        filter.setType (mode < 0 ? juce::dsp::StateVariableTPTFilterType::lowpass : juce::dsp::StateVariableTPTFilterType::highpass);
        const float target = mode < 0 ? lowpassCutoffFor (s.filter) : highpassCutoffFor (s.filter);
        filter.setCutoffFrequency (juce::jlimit (10.0f, static_cast<float> (rate * 0.45), target));
        for (int n = 0; n < numChannels; ++n)
            for (int i = 0; i < numSamples; ++i)
                ch[n][i] = filter.processSample (n, ch[n][i]);
    }

    // Space.
    const float amount = space.getTargetValue();
    if (amount > 0.0f || space.isSmoothing())
    {
        space.skip (numSamples);
        juce::Reverb::Parameters p;
        p.roomSize = 0.72f;
        p.damping = 0.45f;
        p.width = 1.0f;
        p.wetLevel = 0.6f * amount;
        p.dryLevel = 1.0f - 0.35f * amount;
        reverb.setParameters (p);
        if (numChannels == 2)
            reverb.processStereo (ch[0], ch[1], numSamples);
        else
            reverb.processMono (ch[0], numSamples);
    }
}

} // namespace samplex
