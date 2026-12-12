#include "samplex/core/PreviewSampler.h"

#include <algorithm>
#include <cmath>

namespace samplex::core
{

namespace
{
    constexpr double attackSeconds = 0.002;  // click-free start
    constexpr double releaseSeconds = 0.010; // click-free stop
}

void PreviewSampler::prepare (double outputSampleRate) noexcept
{
    outputRate = outputSampleRate > 0.0 ? outputSampleRate : 44100.0;
    attackStep = static_cast<float> (1.0 / std::max (1.0, attackSeconds * outputRate));
    releaseStep = static_cast<float> (1.0 / std::max (1.0, releaseSeconds * outputRate));
    allNotesOff();

    for (auto& v : voices)
        v = Voice {};

    for (auto& p : publishedPositions)
        p.store (-1.0, std::memory_order_relaxed);
}

PreviewSampler::Voice* PreviewSampler::findFreeVoice() noexcept
{
    for (auto& v : voices)
        if (! v.active)
            return &v;

    // Steal: prefer the quietest releasing voice, otherwise the oldest voice.
    Voice* best = nullptr;

    for (auto& v : voices)
        if (v.releasing && (best == nullptr || v.envelope < best->envelope))
            best = &v;

    if (best == nullptr)
        for (auto& v : voices)
            if (best == nullptr || v.age < best->age)
                best = &v;

    return best;
}

void PreviewSampler::noteOn (int note, float velocity) noexcept
{
    if (velocity <= 0.0f)
    {
        noteOff (note); // note-on with velocity 0 is a note-off
        return;
    }

    auto* v = findFreeVoice();
    *v = Voice {};
    v->active = true;
    v->note = note;
    v->velocity = std::clamp (velocity, 0.0f, 1.0f);
    v->age = ++ageCounter;
}

void PreviewSampler::noteOff (int note) noexcept
{
    for (auto& v : voices)
        if (v.active && v.note == note)
            v.releasing = true;
}

void PreviewSampler::allNotesOff() noexcept
{
    for (auto& v : voices)
        if (v.active)
            v.releasing = true;
}

int PreviewSampler::numActiveVoices() const noexcept
{
    return static_cast<int> (std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; }));
}

void PreviewSampler::render (const AudioAsset* asset, float* const* output, int numOutputChannels, int numSamples) noexcept
{
    if (numOutputChannels <= 0 || numSamples <= 0)
        return;

    if (asset == nullptr)
    {
        for (size_t i = 0; i < voices.size(); ++i)
        {
            voices[i].active = false;
            publishedPositions[i].store (-1.0, std::memory_order_relaxed);
        }
        return;
    }

    const auto length = asset->lengthInFrames();
    const auto available = asset->framesAvailable();
    const int srcChannels = asset->numChannels();
    const double increment = asset->sampleRate() / outputRate;

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        for (int i = 0; i < numSamples; ++i)
        {
            if (v.releasing)
            {
                v.envelope -= releaseStep;

                if (v.envelope <= 0.0f)
                {
                    v.active = false;
                    break;
                }
            }
            else if (v.envelope < 1.0f)
            {
                v.envelope = std::min (1.0f, v.envelope + attackStep);
            }

            const auto index = static_cast<SamplePosition> (v.position);

            if (index + 1 >= length)
            {
                v.active = false; // reached the end of the source
                break;
            }

            if (index + 1 >= available)
                continue; // data not decoded yet: stay silent, keep position

            const auto frac = static_cast<float> (v.position - static_cast<double> (index));
            const float gain = v.envelope * v.velocity;

            for (int ch = 0; ch < numOutputChannels; ++ch)
            {
                const float* src = asset->channel (std::min (ch, srcChannels - 1));
                const float s = src[index] + frac * (src[index + 1] - src[index]);
                output[ch][i] += s * gain;
            }

            v.position += increment;
        }
    }

    for (size_t i = 0; i < voices.size(); ++i)
        publishedPositions[i].store (voices[i].active ? voices[i].position : -1.0, std::memory_order_relaxed);
}

} // namespace samplex::core
