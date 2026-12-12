#include "samplex/core/VoiceEngine.h"
#include "samplex/core/SincInterpolator.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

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

struct VoiceEngine::ElasticPool
{
    static constexpr int chunk = 256;                 // output samples per process() call
    static constexpr double maxInputRate = 16.0;      // source frames per output sample
    static constexpr int maxInput = chunk * 16 + 16;

    struct Slot
    {
        Slot() : stretch (12345) {} // fixed seed: reproducible output
        signalsmith::stretch::SignalsmithStretch<float> stretch;
        bool busy = false;
    };

    std::array<Slot, maxElasticVoices> slots;
    std::vector<float> inL, inR, outL, outR, seekL, seekR;

    void prepare (double rate)
    {
        for (auto& s : slots)
        {
            s.stretch.presetDefault (2, static_cast<float> (rate));
            s.busy = false;
        }

        const auto& st = slots[0].stretch;
        const auto seekMax = static_cast<size_t> (st.inputLatency() + maxInputRate * st.outputLatency() + 16);
        inL.assign (maxInput, 0.0f); inR.assign (maxInput, 0.0f);
        outL.assign (chunk, 0.0f); outR.assign (chunk, 0.0f);
        seekL.assign (seekMax, 0.0f); seekR.assign (seekMax, 0.0f);

        // Warm-up: the library sizes some scratch buffers on first use; do that here, not on the audio thread.
        for (auto& s : slots)
        {
            float* in[2] { seekL.data(), seekR.data() };
            s.stretch.outputSeek (in, s.stretch.outputSeekLength (1.0f));
            float* inBlock[2] { inL.data(), inR.data() };
            float* outBlock[2] { outL.data(), outR.data() };
            s.stretch.process (inBlock, chunk, outBlock, chunk);
            s.stretch.reset();
        }
    }
};

VoiceEngine::~VoiceEngine() = default;

int VoiceEngine::elasticTailSamples() const noexcept
{
    const auto& st = elasticPool->slots[0].stretch;
    return st.outputLatency() + st.inputLatency();
}

VoiceEngine::VoiceEngine() : elasticPool (std::make_unique<ElasticPool>())
{
    for (size_t i = 0; i < voices.size(); ++i)
    {
        cursorSource[i].store (0, std::memory_order_relaxed);
        cursorPos[i].store (-1.0, std::memory_order_relaxed);
    }
}

void VoiceEngine::prepare (double outputSampleRate)
{
    outputRate = outputSampleRate > 0.0 ? outputSampleRate : 48000.0;
    fastFadeStep = static_cast<float> (1.0 / std::max (1.0, fastFadeSeconds * outputRate));
    elasticPool->prepare (outputRate);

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

    return newest != nullptr ? newest->displayOffset + newest->position * newest->displayScale : -1.0;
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
    freeElastic (*v);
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
    v->increment = asset->sampleRate() / outputRate * std::pow (2.0, std::clamp (semis, -72.0, 72.0) / 12.0) * globalRatio;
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

    // Heritage playback stage (only when the cue plays its print).
    v->displaySource = cue.heritagePrint ? cue.displaySource : cue.source;
    v->displayOffset = cue.heritagePrint ? cue.displayOffset : 0.0;
    v->displayScale = cue.heritagePrint ? cue.displayScale : 1.0;

    if (cue.heritagePrint)
    {
        v->dac = pb.heritage.dac;
        // Fixed DAC clock (drop-sample): ticks follow the machine rate whatever the pitch.
        // Variable clock: the clock follows the pitch, one tick per print frame.
        v->tickStep = v->dac == HeritageDac::dropSample ? asset->sampleRate() / outputRate : v->increment;
        v->tickPhase = std::nextafter (1.0, 0.0); // latch the first frame right at the start
        v->heldL = v->heldR = 0.0f;
        v->filter.setup (pb.heritage.outputFilterHz, pb.heritage.outputResonance, outputRate);
        v->filter.s1[0] = v->filter.s1[1] = v->filter.s2[0] = v->filter.s2[1] = 0.0f;
    }

    // Elastic / sync: independent pitch and length. Without a free stretcher the voice plays
    // in tape mode (documented limit: maxElasticVoices at once).
    if (pb.timeMode != TimeMode::tape)
        startElastic (*v, *asset, timeFactorFor (pb, cue.range, asset->sampleRate()), std::clamp (semis, -72.0, 72.0));
}

double VoiceEngine::timeFactorFor (const CuePlayback& pb, SourceRange range, double sourceRate) const noexcept
{
    if (pb.timeMode == TimeMode::sync && tempo > 0.0 && range.length() > 0)
    {
        const double cueSeconds = static_cast<double> (range.length()) / sourceRate;
        return std::clamp (static_cast<double> (pb.syncBeats) * 60.0 / tempo / cueSeconds, 1.0 / 16.0, 16.0);
    }

    return pb.timeMode == TimeMode::tape ? 1.0 : static_cast<double> (pb.stretch);
}

void VoiceEngine::freeElastic (Voice& v) noexcept
{
    if (v.elastic >= 0)
        elasticPool->slots[static_cast<size_t> (v.elastic)].busy = false;

    v.elastic = -1;
}

bool VoiceEngine::startElastic (Voice& v, const AudioAsset& asset, double timeFactor, double semitones) noexcept
{
    auto& pool = *elasticPool;
    int index = -1;

    for (int i = 0; i < maxElasticVoices && index < 0; ++i)
        if (! pool.slots[static_cast<size_t> (i)].busy)
            index = i;

    if (index < 0)
        return false;

    auto& slot = pool.slots[static_cast<size_t> (index)];
    slot.busy = true;
    v.elastic = index;
    v.sourceRate = asset.sampleRate();
    v.inputRate = std::clamp (asset.sampleRate() / outputRate / timeFactor, 1.0 / 64.0, ElasticPool::maxInputRate);
    v.inputAccumulator = 0.0;
    v.tailRemaining = -1;
    v.inputEnded = false;

    // Content keeps its frequency in cycles per sample, so compensate the sample-rate change.
    v.elasticTranspose = std::pow (2.0, semitones / 12.0) * asset.sampleRate() / outputRate;
    slot.stretch.setTransposeFactor (static_cast<float> (v.elasticTranspose * globalRatio));

    // Zero-latency start: pre-roll so that the first output sample is the cue start.
    const int seekLength = std::min (static_cast<int> (pool.seekL.size()),
                                     slot.stretch.outputSeekLength (static_cast<float> (v.inputRate)));
    readElasticInput (v, asset, pool.seekL.data(), pool.seekR.data(), seekLength);
    float* in[2] { pool.seekL.data(), pool.seekR.data() };
    slot.stretch.outputSeek (in, seekLength);
    return true;
}

int VoiceEngine::readElasticInput (Voice& v, const AudioAsset& asset, float* left, float* right, int frames) noexcept
{
    const auto available = asset.framesAvailable();
    const float* srcL = asset.channel (0);
    const float* srcR = asset.channel (std::min (1, asset.numChannels() - 1));
    const bool loopMode = isLoopMode (v.pb.mode);
    const bool pingPong = loopMode && v.pb.loopDirection == LoopDirection::pingPong;
    const auto loopLen = v.loopEnd - v.loopStart;
    const double fadeFrames = static_cast<double> (v.pb.edgeFadeMs) * 0.001 * v.sourceRate;

    auto sampleAt = [&] (const float* data, SamplePosition p) { return p >= 0 && p < available ? data[p] : 0.0f; };

    for (int i = 0; i < frames; ++i)
    {
        if (v.inputEnded)
        {
            left[i] = right[i] = 0.0f;
            continue;
        }

        auto p = static_cast<SamplePosition> (v.position);

        if (loopMode)
        {
            if (! v.looping)
                v.looping = v.direction > 0 ? p >= v.loopStart : p < v.loopEnd;

            if (v.looping && loopLen > 0)
            {
                if (pingPong)
                {
                    if (v.direction > 0 && p >= v.loopEnd) { p = v.loopEnd - 2; v.direction = -1; }
                    else if (v.direction < 0 && p < v.loopStart) { p = v.loopStart + 1; v.direction = 1; }
                    p = std::clamp (p, v.loopStart, v.loopEnd - 1);
                }
                else if (v.direction > 0 && p >= v.loopEnd) p -= loopLen;
                else if (v.direction < 0 && p < v.loopStart) p += loopLen;
            }
        }

        const bool outside = p < v.range.start || p >= v.range.end;

        if (outside && ! (loopMode && v.looping))
        {
            v.inputEnded = true;
            left[i] = right[i] = 0.0f;
            continue;
        }

        float l = sampleAt (srcL, p), r = sampleAt (srcR, p);

        if (loopMode && ! pingPong && v.crossfade > 0)
        {
            double t = -1.0;
            SamplePosition other = 0;

            if (v.direction > 0 && p >= v.loopEnd - v.crossfade) { t = static_cast<double> (p - (v.loopEnd - v.crossfade)) / static_cast<double> (v.crossfade); other = p - loopLen; }
            else if (v.direction < 0 && p < v.loopStart + v.crossfade) { t = static_cast<double> ((v.loopStart + v.crossfade) - p) / static_cast<double> (v.crossfade); other = p + loopLen; }

            if (t >= 0.0)
            {
                const auto b = static_cast<float> (t), a = 1.0f - b;
                l = a * l + b * sampleAt (srcL, other);
                r = a * r + b * sampleAt (srcR, other);
            }
        }
        else if (! loopMode && fadeFrames > 0.0)
        {
            const double remaining = v.direction > 0 ? static_cast<double> (v.range.end - p) : static_cast<double> (p - v.range.start + 1);
            const auto g = static_cast<float> (std::min (1.0, remaining / fadeFrames));
            l *= g;
            r *= g;
        }

        left[i] = l;
        right[i] = r;
        v.position = static_cast<double> (p + v.direction);
    }

    return frames;
}

void VoiceEngine::renderElastic (Voice& v, const AudioAsset& asset, float* const* out, int numOut, int numSamples) noexcept
{
    auto& pool = *elasticPool;
    auto& st = pool.slots[static_cast<size_t> (v.elastic)].stretch;

    if (v.pb.timeMode == TimeMode::sync) // follow tempo changes
        v.inputRate = std::clamp (v.sourceRate / outputRate / timeFactorFor (v.pb, v.range, v.sourceRate), 1.0 / 64.0, ElasticPool::maxInputRate);

    // Wait for audio that is still being decoded.
    if (! asset.isComplete())
    {
        const auto needed = static_cast<SamplePosition> (v.position + v.inputRate * numSamples) + st.inputLatency() + 1;
        if (needed >= asset.framesAvailable())
            return;
    }

    int done = 0;

    while (done < numSamples && v.stage != Stage::idle)
    {
        const int n = std::min (ElasticPool::chunk, numSamples - done);
        v.inputAccumulator += n * v.inputRate;
        const int nIn = std::min (ElasticPool::maxInput, static_cast<int> (v.inputAccumulator));
        v.inputAccumulator -= nIn;

        readElasticInput (v, asset, pool.inL.data(), pool.inR.data(), nIn);
        float* in[2] { pool.inL.data(), pool.inR.data() };
        float* o[2] { pool.outL.data(), pool.outR.data() };
        st.process (in, nIn, o, n);

        if (v.inputEnded && v.tailRemaining < 0)
            v.tailRemaining = st.outputLatency() + static_cast<int> (st.inputLatency() / v.inputRate) + n;

        for (int i = 0; i < n; ++i)
        {
            if (v.tailRemaining == 0 || ! advanceEnvelope (v))
            {
                v.stage = Stage::idle;
                break;
            }

            if (v.tailRemaining > 0)
                --v.tailRemaining;

            const float l = pool.outL[static_cast<size_t> (i)] * v.env, r = pool.outR[static_cast<size_t> (i)] * v.env;

            if (numOut >= 2)
            {
                out[0][done + i] += l * v.gainL;
                out[1][done + i] += r * v.gainR;
            }
            else
            {
                out[0][done + i] += 0.5f * (l * v.gainL + r * v.gainR);
            }
        }

        done += n;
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
        float l = 0.0f, r = 0.0f;
        const bool zoh = v.dac != HeritageDac::reconstruct;

        if (! zoh)
        {
            l = SincInterpolator::read (left, available, v.position, ratio);
            r = srcCh > 1 ? SincInterpolator::read (right, available, v.position, ratio) : l;
        }
        else
        {
            // DAC without reconstruction filter: a staircase at the DAC clock, each step holding
            // the print sample at the read position (no interpolation). The staircase is
            // integrated over the output sample (box filter), which keeps the images below
            // the host Nyquist and attenuates, but does not remove, those above it.
            const auto frameAt = [&] (const float* data, double pos)
            {
                const auto n = static_cast<SamplePosition> (std::floor (pos));
                return n >= 0 && n < available ? data[n] : 0.0f;
            };

            double t = v.tickPhase;
            const double end = t + v.tickStep;

            while (true)
            {
                const double next = std::floor (t) + 1.0;
                const double stop = std::min (next, end);
                const auto w = static_cast<float> ((stop - t) / v.tickStep);
                l += v.heldL * w;
                r += v.heldR * w;

                if (next >= end)
                    break;

                // New DAC tick inside this output sample: latch the frame at that moment.
                const double phase = (next - v.tickPhase) / v.tickStep;
                const double pos = v.position + phase * v.increment * v.direction;
                v.heldL = frameAt (left, pos);
                v.heldR = srcCh > 1 ? frameAt (right, pos) : v.heldL;
                t = next;
            }

            v.tickPhase = end - std::floor (end);
        }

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
                // (With a DAC staircase the crossfade partner is still read band-limited; it only
                // lasts the crossfade time.)
            }
        }

        if (v.filter.active)
        {
            l = v.filter.process (0, l);
            r = srcCh > 1 ? v.filter.process (1, r) : l;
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
    // Global pitch change: rescale every sounding voice (block rate).
    if (std::abs (targetGlobalRatio - globalRatio) > 1e-12)
    {
        const double factor = targetGlobalRatio / globalRatio;

        for (auto& v : voices)
        {
            if (v.stage == Stage::idle)
                continue;

            if (v.elastic >= 0)
                elasticPool->slots[static_cast<size_t> (v.elastic)].stretch.setTransposeFactor (static_cast<float> (v.elasticTranspose * targetGlobalRatio));
            else
            {
                v.increment *= factor;
                if (v.dac == HeritageDac::variableClock)
                    v.tickStep *= factor;
            }
        }

        globalRatio = targetGlobalRatio;
    }

    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& v = voices[i];

        if (v.stage != Stage::idle)
        {
            const auto* asset = snap != nullptr ? snap->findAsset (v.source) : nullptr;

            if (asset == nullptr)
                v.stage = Stage::idle; // source removed: its audio is gone, the voice cannot continue
            else if (numOut > 0 && numSamples > 0)
            {
                if (v.elastic >= 0)
                    renderElastic (v, *asset, output, numOut, numSamples);
                else
                    renderVoice (v, *asset, output, numOut, numSamples);
            }

            if (v.stage == Stage::idle)
                freeElastic (v);
        }

        cursorSource[i].store (v.stage != Stage::idle ? v.displaySource.value : 0, std::memory_order_relaxed);
        cursorPos[i].store (v.stage != Stage::idle ? v.displayOffset + v.position * v.displayScale : -1.0, std::memory_order_relaxed);
    }
}

} // namespace samplex::core
