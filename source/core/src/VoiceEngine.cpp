#include "samplex/core/VoiceEngine.h"
#include "samplex/core/SincInterpolator.h"

#include <algorithm>
#include <cmath>

namespace samplex::core
{

namespace
{
    constexpr double fastFadeSeconds = 0.003;
    constexpr double pi = 3.14159265358979323846;

    float dbToGain (float db) noexcept { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

    bool isLoopMode (PlayMode m) noexcept { return m == PlayMode::loopHold || m == PlayMode::loopToggle; }
    bool isToggleMode (PlayMode m) noexcept { return m == PlayMode::toggle || m == PlayMode::loopToggle; }
    bool releasesOnNoteOff (PlayMode m) noexcept { return m == PlayMode::gate || m == PlayMode::loopHold; }

    bool channelMatches (int filter, int channel) noexcept { return filter == 0 || filter == channel; }
}

void InstrumentSnapshot::rebuildNoteMap()
{
    for (auto& v : noteMap)
        v.clear();

    for (size_t i = 0; i < cues.size(); ++i)
    {
        const int note = cues[i].playback.midiNote;

        if (note >= 0 && note < 128)
            noteMap[static_cast<size_t> (note)].push_back (static_cast<int> (i));
    }
}

VoiceEngine::VoiceEngine() noexcept
{
    for (size_t i = 0; i < voices.size(); ++i)
    {
        cursorSource[i].store (0, std::memory_order_relaxed);
        cursorPos[i].store (-1.0, std::memory_order_relaxed);
    }
}

void VoiceEngine::prepare (double outputSampleRate) noexcept
{
    outputRate = outputSampleRate > 0.0 ? outputSampleRate : 48000.0;
    fastFadeStep = static_cast<float> (1.0 / std::max (1.0, fastFadeSeconds * outputRate));

    for (auto& v : voices)
        v = Voice {};

    pedalDown.fill (false);
}

VoiceEngine::Voice* VoiceEngine::allocate() noexcept
{
    // Enforce the polyphony limit by fading out the oldest sounding voice.
    if (numSoundingVoices() >= maxPolyphony)
    {
        Voice* oldest = nullptr;

        for (auto& v : voices)
            if (isSounding (v) && (oldest == nullptr || v.age < oldest->age))
                oldest = &v;

        if (oldest != nullptr)
            fadeOut (*oldest);
    }

    for (auto& v : voices)
        if (v.stage == Stage::idle)
            return &v;

    // All slots busy (only possible with extreme retriggering): reuse the quietest fading voice.
    Voice* quietest = nullptr;

    for (auto& v : voices)
        if (v.stage == Stage::fade && (quietest == nullptr || v.env < quietest->env))
            quietest = &v;

    return quietest != nullptr ? quietest : &voices[0];
}

void VoiceEngine::noteOn (const InstrumentSnapshot* snap, int channel, int note, float velocity) noexcept
{
    if (velocity <= 0.0f)
    {
        noteOff (channel, note);
        return;
    }

    if (snap == nullptr || note < 0 || note > 127)
        return;

    if (snap->keyMode == KeyMode::chromatic && snap->hasChromatic)
    {
        const int root = snap->chromatic.playback.midiNote >= 0 ? snap->chromatic.playback.midiNote : 60;
        toggleOrStart (*snap, snap->chromatic, channel, note, velocity, static_cast<float> (note - root));
        return;
    }

    bool triggered = false;

    for (const int index : snap->noteMap[static_cast<size_t> (note)])
    {
        const auto& cue = snap->cues[static_cast<size_t> (index)];

        if (! channelMatches (cue.playback.midiChannel, channel))
            continue;

        triggered = true;
        toggleOrStart (*snap, cue, channel, note, velocity, 0.0f);
    }

    if (triggered)
        return;

    if (snap->keyMode == KeyMode::hybrid && snap->hasChromatic)
    {
        const int root = snap->chromatic.playback.midiNote >= 0 ? snap->chromatic.playback.midiNote : 60;
        toggleOrStart (*snap, snap->chromatic, channel, note, velocity, static_cast<float> (note - root));
    }
    else if (snap->hasFallback)
    {
        startVoice (*snap, snap->fallback, channel, note, velocity);
    }
}

void VoiceEngine::toggleOrStart (const InstrumentSnapshot& snap, const PlayableCue& cue, int channel, int note, float velocity, float extraSemitones) noexcept
{
    if (isToggleMode (cue.playback.mode))
    {
        bool stopped = false;

        for (auto& v : voices)
            if (isSounding (v) && v.stage != Stage::release && v.cue == cue.id && v.note == note)
            {
                release (v);
                stopped = true;
            }

        if (stopped)
            return; // this note was the "stop" press
    }

    startVoice (snap, cue, channel, note, velocity, extraSemitones);
}

void VoiceEngine::trigger (const InstrumentSnapshot* snap, const PlayableCue& cue, int channel, int note, float velocity) noexcept
{
    if (snap != nullptr && velocity > 0.0f)
        toggleOrStart (*snap, cue, channel, note, velocity, 0.0f);
}

double VoiceEngine::positionOf (int channel, int note) const noexcept
{
    const Voice* newest = nullptr;

    for (const auto& v : voices)
        if (isSounding (v) && v.channel == channel && v.note == note && (newest == nullptr || v.age > newest->age))
            newest = &v;

    return newest != nullptr ? newest->position : -1.0;
}

void VoiceEngine::startVoice (const InstrumentSnapshot& snap, const PlayableCue& cue, int channel, int note, float velocity, float extraSemitones) noexcept
{
    const auto* asset = snap.findAsset (cue.source);

    if (asset == nullptr || cue.range.isEmpty())
        return;

    const auto& pb = cue.playback;

    // Choke group: stop other voices in the same group. Mono: stop earlier voices of this cue.
    for (auto& v : voices)
    {
        if (! isSounding (v) && v.stage != Stage::release)
            continue;

        const bool choked = pb.chokeGroup > 0 && v.pb.chokeGroup == pb.chokeGroup;
        const bool selfMono = pb.mono && v.cue == cue.id;

        if (choked || selfMono)
            fadeOut (v);
    }

    auto* v = allocate();
    *v = Voice {};
    v->cue = cue.id;
    v->source = cue.source;
    v->range = cue.range;
    v->pb = pb;
    v->channel = channel;
    v->note = note;
    v->held = true;
    v->age = ++ageCounter;

    const double semis = static_cast<double> (pb.pitchSemitones) + static_cast<double> (extraSemitones)
                       + static_cast<double> (pb.fineCents) / 100.0;
    v->increment = asset->sampleRate() / outputRate * std::pow (2.0, std::clamp (semis, -72.0, 72.0) / 12.0);
    v->direction = pb.reverse ? -1 : 1;
    v->position = pb.reverse ? static_cast<double> (cue.range.end - 1) : static_cast<double> (cue.range.start);

    // Loop region inside the cue range.
    v->loopStart = (pb.loopStart >= cue.range.start && pb.loopStart < cue.range.end) ? pb.loopStart : cue.range.start;
    v->loopEnd = (pb.loopEnd > v->loopStart && pb.loopEnd <= cue.range.end) ? pb.loopEnd : cue.range.end;
    const auto loopLen = v->loopEnd - v->loopStart;
    auto xf = static_cast<SamplePosition> (pb.loopCrossfadeMs * 0.001 * asset->sampleRate());
    xf = std::min (xf, loopLen / 2);
    xf = std::min (xf, pb.reverse ? asset->lengthInFrames() - v->loopEnd : v->loopStart); // needs audio outside the loop
    v->crossfade = std::max<SamplePosition> (0, xf);

    const auto samplesFor = [this] (float ms) { return std::max (1.0, static_cast<double> (ms) * 0.001 * outputRate); };
    v->attackStep = static_cast<float> (1.0 / samplesFor (pb.attackMs));
    v->decayStep = pb.decayMs > 0.0f ? static_cast<float> ((1.0 - pb.sustain) / samplesFor (pb.decayMs)) : 1.0f;
    v->edgeFadeSamples = static_cast<float> (pb.edgeFadeMs * 0.001 * outputRate);
    v->stage = Stage::attack;

    const float vel = std::clamp (velocity, 0.0f, 1.0f);
    const float level = dbToGain (pb.gainDb) * ((1.0f - pb.velocitySensitivity) + pb.velocitySensitivity * vel);

    if (asset->numChannels() == 1)
    {
        const double theta = (static_cast<double> (pb.pan) + 1.0) * pi / 4.0; // constant power, unity at centre
        v->gainL = level * static_cast<float> (std::cos (theta) * std::sqrt (2.0));
        v->gainR = level * static_cast<float> (std::sin (theta) * std::sqrt (2.0));
    }
    else
    {
        v->gainL = level * std::min (1.0f, 1.0f - pb.pan); // balance for stereo sources
        v->gainR = level * std::min (1.0f, 1.0f + pb.pan);
    }
}

void VoiceEngine::release (Voice& v) noexcept
{
    if (v.stage == Stage::idle || v.stage == Stage::fade || v.stage == Stage::release)
        return;

    v.stage = Stage::release;
    v.releaseStep = static_cast<float> (std::max (1e-6, static_cast<double> (v.env) / std::max (1.0, static_cast<double> (v.pb.releaseMs) * 0.001 * outputRate)));
}

void VoiceEngine::fadeOut (Voice& v) noexcept
{
    if (v.stage == Stage::idle)
        return;

    v.stage = Stage::fade;
    v.fadeStep = std::max (fastFadeStep * v.env, 1e-6f);
}

void VoiceEngine::noteOff (int channel, int note) noexcept
{
    for (auto& v : voices)
    {
        if (v.stage == Stage::idle || ! v.held || v.note != note || v.channel != channel)
            continue;

        v.held = false;

        if (! releasesOnNoteOff (v.pb.mode))
            continue;

        if (pedalDown[static_cast<size_t> (std::clamp (channel, 0, 16))])
            v.sustained = true;
        else
            release (v);
    }
}

void VoiceEngine::sustainPedal (int channel, bool down) noexcept
{
    const auto ch = static_cast<size_t> (std::clamp (channel, 0, 16));
    pedalDown[ch] = down;

    if (down)
        return;

    for (auto& v : voices)
        if (v.sustained && static_cast<size_t> (std::clamp (v.channel, 0, 16)) == ch)
        {
            v.sustained = false;
            release (v);
        }
}

void VoiceEngine::allNotesOff() noexcept
{
    for (auto& v : voices)
    {
        v.held = false;
        v.sustained = false;
        release (v);
    }

    pedalDown.fill (false);
}

void VoiceEngine::panic() noexcept
{
    for (auto& v : voices)
        fadeOut (v);

    pedalDown.fill (false);
}

int VoiceEngine::numSoundingVoices() const noexcept
{
    return static_cast<int> (std::count_if (voices.begin(), voices.end(), [this] (const Voice& v) { return isSounding (v); }));
}

int VoiceEngine::numActiveSlots() const noexcept
{
    return static_cast<int> (std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.stage != Stage::idle; }));
}

bool VoiceEngine::advanceEnvelope (Voice& v) noexcept
{
    switch (v.stage)
    {
        case Stage::attack:
            v.env += v.attackStep;
            if (v.env >= 1.0f) { v.env = 1.0f; v.stage = v.pb.decayMs > 0.0f ? Stage::decay : Stage::sustain; }
            break;
        case Stage::decay:
            v.env -= v.decayStep;
            if (v.env <= v.pb.sustain) { v.env = v.pb.sustain; v.stage = Stage::sustain; }
            break;
        case Stage::sustain:
            break;
        case Stage::release:
            v.env -= v.releaseStep;
            break;
        case Stage::fade:
            v.env -= v.fadeStep;
            break;
        case Stage::idle:
            return false;
    }

    if (v.env <= 0.0f && (v.stage == Stage::release || v.stage == Stage::fade))
    {
        v.stage = Stage::idle;
        return false;
    }

    return true;
}

void VoiceEngine::renderVoice (Voice& v, const AudioAsset& asset, float* const* out, int numOut, int numSamples) noexcept
{
    const auto available = asset.framesAvailable();
    const int srcCh = asset.numChannels();
    const float* left = asset.channel (0);
    const float* right = asset.channel (std::min (1, srcCh - 1));
    const bool loopMode = isLoopMode (v.pb.mode);
    const bool pingPong = loopMode && v.pb.loopDirection == LoopDirection::pingPong;
    const double loopLen = static_cast<double> (v.loopEnd - v.loopStart);

    for (int i = 0; i < numSamples; ++i)
    {
        // Wait for data that is still being decoded.
        const auto needed = static_cast<SamplePosition> (v.position) + SincInterpolator::halfTaps;

        if (needed >= available && available < asset.lengthInFrames())
            break;

        // Loop handling.
        if (loopMode)
        {
            if (! v.looping)
                v.looping = v.direction > 0 ? v.position >= static_cast<double> (v.loopStart)
                                            : v.position < static_cast<double> (v.loopEnd);

            if (v.looping && loopLen > 0.0)
            {
                if (pingPong)
                {
                    if (v.direction > 0 && v.position >= static_cast<double> (v.loopEnd) - 1.0)
                    { v.position = 2.0 * (static_cast<double> (v.loopEnd) - 1.0) - v.position; v.direction = -1; }
                    else if (v.direction < 0 && v.position < static_cast<double> (v.loopStart))
                    { v.position = 2.0 * static_cast<double> (v.loopStart) - v.position; v.direction = 1; }
                }
                else if (v.direction > 0 && v.position >= static_cast<double> (v.loopEnd))
                    v.position -= loopLen;
                else if (v.direction < 0 && v.position < static_cast<double> (v.loopStart))
                    v.position += loopLen;
            }
        }

        // End of the cue (non-looping).
        const bool outside = v.direction > 0 ? v.position >= static_cast<double> (v.range.end)
                                             : v.position < static_cast<double> (v.range.start);

        if (outside && ! (loopMode && v.looping))
        {
            v.stage = Stage::idle;
            break;
        }

        if (! advanceEnvelope (v))
            break;

        // Short fade before the cue end to avoid a click (not needed while looping).
        float edge = 1.0f;

        if (! (loopMode && v.looping) && v.edgeFadeSamples > 0.0f)
        {
            const double remaining = (v.direction > 0 ? static_cast<double> (v.range.end) - v.position
                                                      : v.position - static_cast<double> (v.range.start)) / v.increment;
            edge = static_cast<float> (std::min (1.0, remaining / static_cast<double> (v.edgeFadeSamples)));
        }

        const double ratio = v.increment;
        float l = SincInterpolator::read (left, available, v.position, ratio);
        float r = srcCh > 1 ? SincInterpolator::read (right, available, v.position, ratio) : l;

        // Forward/backward loop crossfade towards the audio just before (or after) the loop.
        if (loopMode && ! pingPong && v.crossfade > 0)
        {
            const double xf = static_cast<double> (v.crossfade);
            double t = -1.0, other = 0.0;

            if (v.direction > 0 && v.position >= static_cast<double> (v.loopEnd) - xf)
            {
                t = (v.position - (static_cast<double> (v.loopEnd) - xf)) / xf;
                other = v.position - loopLen;
            }
            else if (v.direction < 0 && v.position < static_cast<double> (v.loopStart) + xf)
            {
                t = ((static_cast<double> (v.loopStart) + xf) - v.position) / xf;
                other = v.position + loopLen;
            }

            if (t >= 0.0)
            {
                // Linear (equal-gain) crossfade: both sides come from the same recording and are
                // usually correlated, where an equal-power fade would bulge by up to +3 dB.
                const auto b = static_cast<float> (t), a = 1.0f - b;
                l = a * l + b * SincInterpolator::read (left, available, other, ratio);
                r = srcCh > 1 ? a * r + b * SincInterpolator::read (right, available, other, ratio) : l;
            }
        }

        const float g = v.env * edge;

        if (numOut >= 2)
        {
            out[0][i] += l * g * v.gainL;
            out[1][i] += r * g * v.gainR;
        }
        else
        {
            out[0][i] += 0.5f * (l * v.gainL + r * v.gainR) * g;
        }

        v.position += v.increment * v.direction;
    }
}

void VoiceEngine::render (const InstrumentSnapshot* snap, float* const* output, int numOut, int numSamples) noexcept
{
    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& v = voices[i];

        if (v.stage != Stage::idle)
        {
            const auto* asset = snap != nullptr ? snap->findAsset (v.source) : nullptr;

            if (asset == nullptr)
                v.stage = Stage::idle; // source removed: its audio is gone, the voice cannot continue
            else if (numOut > 0 && numSamples > 0)
                renderVoice (v, *asset, output, numOut, numSamples);
        }

        cursorSource[i].store (v.stage != Stage::idle ? v.source.value : 0, std::memory_order_relaxed);
        cursorPos[i].store (v.stage != Stage::idle ? v.position : -1.0, std::memory_order_relaxed);
    }
}

} // namespace samplex::core
