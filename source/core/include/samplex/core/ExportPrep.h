#pragma once

#include <vector>

namespace samplex::core
{

/** Final touches before an export leaves SampleX (Suno upload, DAW): trims silence, keeps
    the length within limits (looping a short take up to the minimum, cutting a long one with
    a fade), and normalises the peak. Offline, allocates; never on the audio thread. */
struct ExportOptions
{
    double sampleRate = 48000.0;
    bool trimSilence = true;
    float silenceDb = -50.0f;     // below this (peak), start and end count as silence
    bool normalize = true;
    float peakDb = -1.0f;         // target peak after normalising
    double minSeconds = 6.0;      // shorter material is repeated up to this length (0 = off)
    double maxSeconds = 60.0;     // longer material is cut with a fade (0 = no limit)
    double fadeOutMs = 30.0;      // fade at a cut
};

struct ExportReport
{
    double seconds = 0.0;
    bool trimmed = false, looped = false, cut = false, silent = false;
    float gainDb = 0.0f;
    int repeats = 1;
};

/** channels: one vector per channel, all the same length. */
ExportReport prepareExport (std::vector<std::vector<float>>& channels, const ExportOptions&);

} // namespace samplex::core
