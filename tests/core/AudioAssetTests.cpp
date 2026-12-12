#include <catch2/catch_test_macros.hpp>

#include "samplex/core/AudioAsset.h"

using namespace samplex::core;

TEST_CASE ("asset allocates its full length up front and publishes progress", "[asset]")
{
    AudioAsset a (AssetId { 7 }, 2, 1000, 48000.0, "/tmp/x.wav");
    CHECK (a.numChannels() == 2);
    CHECK (a.lengthInFrames() == 1000);
    CHECK (a.framesAvailable() == 0);
    CHECK_FALSE (a.isComplete());

    const float* before = a.channel (0);
    a.writePointer (0)[0] = 0.5f;
    a.publishFrames (500);
    CHECK (a.framesAvailable() == 500);
    CHECK (a.channel (0) == before); // never reallocated
    CHECK (a.channel (0)[0] == 0.5f);

    a.publishFrames (200); // monotonic
    CHECK (a.framesAvailable() == 500);

    a.publishFrames (5000); // clamped
    CHECK (a.isComplete());
    CHECK (a.framesAvailable() == 1000);
}

TEST_CASE ("asset failure flag", "[asset]")
{
    AudioAsset a (AssetId { 1 }, 1, 10, 44100.0, {});
    CHECK_FALSE (a.hasFailed());
    a.markFailed();
    CHECK (a.hasFailed());
}
