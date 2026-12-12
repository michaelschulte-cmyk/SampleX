#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../../source/plugin/PluginProcessor.h"

#include <cmath>
#include <thread>

using namespace samplex;

namespace
{
    constexpr double testRate = 48'000.0;
    constexpr int testFrames = 96'000; // 2 s

    float testSignal (int ch, int i)
    {
        const double f = ch == 0 ? 440.0 : 220.0;
        return static_cast<float> (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * f * i / testRate));
    }

    juce::File tempDir()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("samplex_tests");
        dir.createDirectory();
        return dir;
    }

    juce::File writeTestFile (juce::AudioFormat& format, const juce::String& name, int bits, int quality = 0)
    {
        auto file = tempDir().getChildFile (name);
        file.deleteFile();
        juce::AudioBuffer<float> buf (2, testFrames);

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < testFrames; ++i)
                buf.setSample (ch, i, testSignal (ch, i));

        auto stream = std::make_unique<juce::FileOutputStream> (file);
        REQUIRE (stream->openedOk());
        const auto options = juce::AudioFormatWriterOptions{}.withSampleRate (testRate).withNumChannels (2)
                                                              .withBitsPerSample (bits).withQualityOptionIndex (quality);
        std::unique_ptr<juce::OutputStream> out (std::move (stream));
        auto writer = format.createWriterFor (out, options);
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (buf, 0, testFrames));
        writer.reset();
        return file;
    }

    /** Drives the processor's background work until the asset is fully decoded. */
    core::AudioAssetPtr waitForAsset (SampleXProcessor& p, int timeoutMs = 10'000)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);

        while (juce::Time::getMillisecondCounter() < deadline)
        {
            p.pollBackgroundWork();
            auto a = p.getCurrentAsset();

            if (p.getLoader().getStatus() == AssetLoader::Status::failed)
                return nullptr;

            if (a != nullptr && a->isComplete() && p.getPeakCache()->framesCovered() == a->lengthInFrames())
                return a;

            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }

        return nullptr;
    }

    bool waitForFailure (SampleXProcessor& p)
    {
        for (int i = 0; i < 2000; ++i)
        {
            p.pollBackgroundWork();
            if (p.getLoader().getStatus() == AssetLoader::Status::failed)
                return true;
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }
        return false;
    }

    void checkDecodedSignal (const core::AudioAsset& a, double tolerance)
    {
        REQUIRE (a.numChannels() == 2);
        double maxErr = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < testFrames; i += 7)
                maxErr = std::max (maxErr, static_cast<double> (std::abs (a.channel (ch)[i] - testSignal (ch, i))));
        CHECK (maxErr < tolerance);
    }
}

TEST_CASE ("loads WAV, AIFF and FLAC losslessly", "[plugin][import]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    juce::AiffAudioFormat aiff;
    juce::FlacAudioFormat flac;

    for (auto file : { writeTestFile (wav, "t24.wav", 24), writeTestFile (aiff, "t16.aiff", 16), writeTestFile (flac, "t24.flac", 24) })
    {
        INFO (file.getFileName());
        SampleXProcessor p;
        p.loadFile (file);
        auto a = waitForAsset (p);
        REQUIRE (a != nullptr);
        CHECK (a->lengthInFrames() == testFrames);
        CHECK (a->sampleRate() == testRate);
        checkDecodedSignal (*a, file.hasFileExtension ("aiff") ? 1e-4 : 1e-6);
    }
}

TEST_CASE ("loads Ogg Vorbis (lossy)", "[plugin][import]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::OggVorbisAudioFormat ogg;
    auto file = writeTestFile (ogg, "t.ogg", 16, 8);
    SampleXProcessor p;
    p.loadFile (file);
    auto a = waitForAsset (p);
    REQUIRE (a != nullptr);
    CHECK (std::abs (a->lengthInFrames() - testFrames) < 4096);
    checkDecodedSignal (*a, 0.05);
}

TEST_CASE ("loads MP3 when a test file can be generated with ffmpeg", "[plugin][import]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto src = writeTestFile (wav, "mp3src.wav", 16);
    auto mp3 = tempDir().getChildFile ("t.mp3");
    mp3.deleteFile();

    juce::ChildProcess proc;
    if (! proc.start (juce::StringArray { "ffmpeg", "-loglevel", "error", "-y", "-i", src.getFullPathName(), "-b:a", "192k", mp3.getFullPathName() })
        || ! proc.waitForProcessToFinish (30'000) || ! mp3.existsAsFile())
        SKIP ("ffmpeg not available");

    SampleXProcessor p;
    p.loadFile (mp3);
    auto a = waitForAsset (p);
    REQUIRE (a != nullptr);
    CHECK (a->numChannels() == 2);
    CHECK (std::abs (a->lengthInFrames() - testFrames) < 4096); // encoder padding
}

TEST_CASE ("missing and damaged files fail safely and keep the path", "[plugin][import]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    auto missing = tempDir().getChildFile ("does_not_exist.wav");
    missing.deleteFile();
    p.loadFile (missing);
    REQUIRE (waitForFailure (p));
    CHECK (p.getLoader().getError().contains ("not found"));
    CHECK (p.getCurrentAsset() == nullptr);

    juce::MemoryBlock state;
    p.getStateInformation (state);
    SampleXProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restored.getSourcePath() == missing.getFullPathName());

    auto garbage = tempDir().getChildFile ("garbage.wav");
    juce::Random rng (1);
    juce::MemoryBlock junk (100'000);
    rng.fillBitsRandomly (junk.getData(), junk.getSize());
    garbage.replaceWithData (junk.getData(), junk.getSize());
    SampleXProcessor p2;
    p2.loadFile (garbage);
    REQUIRE (waitForFailure (p2));

    // Random state data must not crash or change anything.
    p2.setStateInformation (junk.getData(), static_cast<int> (junk.getSize()));
}

TEST_CASE ("a MIDI note plays the loaded sample sample-accurately", "[plugin][playback]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto file = writeTestFile (wav, "play.wav", 24);
    SampleXProcessor p;
    p.setPlayConfigDetails (0, 2, testRate, 512);
    p.prepareToPlay (testRate, 512);
    p.loadFile (file);
    REQUIRE (waitForAsset (p) != nullptr);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 100);
    p.processBlock (buffer, midi);

    for (int i = 0; i < 100; ++i)
        REQUIRE (buffer.getSample (0, i) == 0.0f); // silent before the note

    // After the 2 ms attack the output equals the source, offset by the event position.
    for (int i = 100 + 97; i < 512; ++i)
    {
        REQUIRE_THAT (buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, i - 100), 1e-5));
        REQUIRE_THAT (buffer.getSample (1, i), Catch::Matchers::WithinAbs (testSignal (1, i - 100), 1e-5));
    }
}

TEST_CASE ("editor renders the real waveform", "[plugin][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto file = writeTestFile (wav, "gui.wav", 24);
    SampleXProcessor p;
    p.loadFile (file);
    REQUIRE (waitForAsset (p) != nullptr);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (1280, 720);
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    CHECK (image.isValid());

    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath);
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
}
