#pragma once

#include "samplex/core/AudioAsset.h"

#include <atomic>
#include <cstdint>

namespace samplex::core
{

/** Source DNA: the virtual recording medium the sample came from, before any sampler.
    Signal chain: original -> Source DNA (this) -> Heritage record stage -> Heritage playback
    -> cue processing -> output effects. The medium is rendered offline into a new asset of the
    same length and rate (non-destructive: the original stays untouched), so that cue positions
    stay valid and Heritage prints are made from the coloured source.

    The models follow textbook signal paths (see docs/SOURCE_DNA.md): tape uses record
    pre-emphasis, saturation, de-emphasis, playback-head losses (Wallace spacing loss and gap
    loss formulas), head bump, wow/flutter and hiss; vinyl uses bass mono-summing at the cut,
    stylus/groove distortion, the moving-magnet cartridge resonance, turntable wow, rumble,
    surface noise and crackle. Parameter values are estimates from public specifications,
    not measurements of a particular machine. */
enum class MediaType : std::uint8_t { clean, vinyl, reel, cassette };

struct MediaDna
{
    MediaType type = MediaType::clean;
    float character = 0.6f;   // 0 .. 1: colouring (EQ, bandwidth, head bump, cartridge) and saturation curve
    float noise = 0.25f;      // 0 .. 1: hiss / surface noise / rumble level
    float driveDb = 0.0f;     // -6 .. +18: level into the medium (saturation)
    // Advanced
    float wow = 0.5f;         // 0 .. 1: speed instability, scaled to the medium's typical range
    float wear = 0.2f;        // 0 .. 1: vinyl crackle and clicks, tape dropouts and head wear
    int tapeSpeed = 1;        // reel: 0 = 7.5 ips, 1 = 15 ips, 2 = 30 ips
    std::uint32_t seed = 1;   // noise and crackle are reproducible
    bool levelMatch = true;   // match the programme level to the original (fair A/B)

    [[nodiscard]] bool isActive() const noexcept { return type != MediaType::clean; }
    void sanitise() noexcept;
    friend bool operator== (const MediaDna&, const MediaDna&) = default;
};

namespace media
{
    struct Info
    {
        const char* name;     // GUI
        const char* title;    // panel title
        const char* summary;  // one line
    };

    [[nodiscard]] Info info (MediaType) noexcept;

    /** Renders the whole source through the medium. Offline, allocates, never on the audio
        thread. Same length, channels (at most 2) and rate as the source. The level of the
        programme is matched to the original (noise is added after matching), so that A/B
        compares colour, not loudness. Returns nullptr when cancelled. */
    [[nodiscard]] AudioAssetPtr render (const AudioAsset& source, const MediaDna&, AssetId printId,
                                        const std::atomic<bool>* cancel = nullptr);
}

} // namespace samplex::core
