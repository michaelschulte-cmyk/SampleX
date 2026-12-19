#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../../source/plugin/PluginProcessor.h"
#include "../../source/plugin/WaveformView.h"
#include "../../source/plugin/PadGrid.h"
#include "../../source/plugin/PluginEditor.h"

#include <cmath>
#include <map>
#include <set>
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
            const auto* slot = p.getActiveSlot();

            if (slot == nullptr || slot->status == SourceManager::Status::failed || slot->status == SourceManager::Status::missing)
                return nullptr;

            if (slot->status == SourceManager::Status::ready && slot->peaks->framesCovered() == slot->asset->lengthInFrames())
                return slot->asset;

            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }

        return nullptr;
    }

    bool waitForFailure (SampleXProcessor& p)
    {
        for (int i = 0; i < 2000; ++i)
        {
            p.pollBackgroundWork();
            const auto* slot = p.getActiveSlot();
            if (slot != nullptr && (slot->status == SourceManager::Status::failed || slot->status == SourceManager::Status::missing))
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
        CHECK (juce::approximatelyEqual (a->sampleRate(), testRate));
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
    CHECK (p.getActiveSlot()->message.contains ("not found"));
    CHECK (p.getActiveSlot()->asset == nullptr);

    juce::MemoryBlock state;
    p.getStateInformation (state);
    SampleXProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (restored.getActiveSlot() != nullptr);
    CHECK (restored.getActiveSlot()->ref.path == missing.getFullPathName());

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
        REQUIRE (std::abs (buffer.getSample (0, i)) <= 0.0f); // exactly silent before the note

    // After the 2 ms attack the output equals the source, offset by the event position.
    for (int i = 100 + 97; i < 512; ++i)
    {
        REQUIRE_THAT (buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, i - 100), 1e-5));
        REQUIRE_THAT (buffer.getSample (1, i), Catch::Matchers::WithinAbs (testSignal (1, i - 100), 1e-5));
    }
}

TEST_CASE ("cues play from their mapped notes with their own settings", "[plugin][playback]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto file = writeTestFile (wav, "cueplay.wav", 24);
    SampleXProcessor p;
    p.setPlayConfigDetails (0, 2, testRate, 512);
    p.prepareToPlay (testRate, 512);
    p.loadFile (file);
    REQUIRE (waitForAsset (p) != nullptr);

    const auto first = p.addCue ({ 10'000, 20'000 });
    const auto second = p.addCue ({ 30'000, 40'000 });
    REQUIRE (first);
    REQUIRE (second);
    REQUIRE (p.getCues().find (*first)->playback.midiNote == 36);
    REQUIRE (p.getCues().find (*second)->playback.midiNote == 37);

    auto play = [&p] (int note, juce::AudioBuffer<float>& buffer)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        buffer.clear();
        p.processBlock (buffer, midi);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        juce::AudioBuffer<float> flush (2, 512);
        p.processBlock (flush, off);
        p.processBlock (flush, off);
    };

    juce::AudioBuffer<float> buffer (2, 512);
    play (37, buffer);

    for (int i = 60; i < 512; ++i)
        REQUIRE_THAT (buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, 30'000 + i), 1e-5));

    // Once the source has cues, unmapped notes are silent.
    play (60, buffer);
    CHECK (buffer.getMagnitude (0, 512) <= 0.0f);

    // Settings are undoable and change the sound: reverse plays backwards from the cue end.
    auto pb = p.getCues().find (*first)->playback;
    pb.reverse = true;
    REQUIRE (p.setCuePlayback (*first, pb));
    play (36, buffer);

    for (int i = 60; i < 512; ++i)
        REQUIRE_THAT (buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, 19'999 - i), 1e-5));

    REQUIRE (p.undo());
    CHECK_FALSE (p.getCues().find (*first)->playback.reverse);

    // A knob drag is one undo step, however many values it passes through.
    p.beginCueEditGesture();
    for (int st = 1; st <= 12; ++st)
    {
        pb = p.getCues().find (*first)->playback;
        pb.pitchSemitones = static_cast<float> (st);
        p.setCuePlayback (*first, pb);
    }
    p.endCueEditGesture();
    CHECK (p.getCues().find (*first)->playback.pitchSemitones >= 12.0f);
    REQUIRE (p.undo());
    CHECK (p.getCues().find (*first)->playback.pitchSemitones <= 0.0f);
}

namespace
{
    struct Rig
    {
        juce::ScopedJuceInitialiser_GUI init;
        SampleXProcessor p;
        juce::AudioBuffer<float> buffer { 2, 512 };

        explicit Rig (const juce::String& name)
        {
            juce::WavAudioFormat wav;
            p.setPlayConfigDetails (0, 2, testRate, 512);
            p.prepareToPlay (testRate, 512);
            p.loadFile (writeTestFile (wav, name, 24));
            REQUIRE (waitForAsset (p) != nullptr);
        }

        /** One 512-sample block with the given note-ons (sample offset, note), then background work. */
        void block (std::initializer_list<std::pair<int, int>> notes = {})
        {
            juce::MidiBuffer midi;
            for (auto [offset, note] : notes)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), offset);
            buffer.clear();
            p.processBlock (buffer, midi);
            p.pollBackgroundWork();
        }
    };
}

TEST_CASE ("learn maps the next key to the cue without playing it (methods A and B)", "[plugin][mapping]")
{
    Rig r ("learn.wav");
    const auto a = r.p.addCue ({ 1000, 2000 });
    const auto b = r.p.addCue ({ 3000, 4000 });
    REQUIRE ((a && b));
    REQUIRE (r.p.assignNote (*b, 50));

    r.p.armLearn (*a);
    r.block ({ { 10, 50 } });
    CHECK (r.buffer.getMagnitude (0, 512) <= 0.0f);         // captured, not played
    CHECK (r.p.getCues().find (*a)->playback.midiNote == 50);
    CHECK (r.p.getCues().find (*b)->playback.midiNote == -1); // replace: b lost the key
    CHECK_FALSE (r.p.getLearnTarget().isValid());

    // Next press plays normally.
    r.block ({ { 0, 50 } });
    CHECK (r.buffer.getMagnitude (0, 512) > 0.1f);

    // Layer mode keeps both cues on the key.
    r.p.setLayerOnCollision (true);
    REQUIRE (r.p.assignNote (*b, 50));
    CHECK (r.p.getCues().find (*a)->playback.midiNote == 50);
    CHECK (r.p.getCues().find (*b)->playback.midiNote == 50);

    // One undo step per mapping.
    REQUIRE (r.p.undo());
    CHECK (r.p.getCues().find (*b)->playback.midiNote == -1);
}

TEST_CASE ("the key that is held is known, for hold pad + click (method B)", "[plugin][mapping]")
{
    Rig r ("held.wav");
    CHECK (r.p.getHeldNote() == -1);
    r.block ({ { 0, 45 } });
    CHECK (r.p.getHeldNote() == 45);
    r.p.padPressed (60, 1.0f);
    r.block();
    CHECK (r.p.getHeldNote() == 60);
    r.p.padReleased (60);
    r.block();
    CHECK (r.p.getHeldNote() == 45);

    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOff (1, 45), 0);
    r.p.processBlock (r.buffer, midi);
    r.p.pollBackgroundWork();
    CHECK (r.p.getHeldNote() == -1);
}

TEST_CASE ("a selection dropped on a pad becomes a cue on that note (method C)", "[plugin][mapping]")
{
    Rig r ("dropc.wav");
    const auto id = r.p.addCueOnNote ({ 5000, 9000 }, 40);
    REQUIRE (id);
    CHECK (r.p.getCues().find (*id)->playback.midiNote == 40);
    CHECK (r.p.getSelectedCue() == *id);
    REQUIRE (r.p.undo());
    CHECK (r.p.getCues().size() == 0);
}

TEST_CASE ("live chop marks slices at the exact playback position (method D)", "[plugin][mapping]")
{
    Rig r ("chop.wav");
    r.p.startLiveChop();
    REQUIRE (r.p.isLiveChopping());
    r.block();                        // chop playback starts at sample 0 of this block
    r.block ({ { 100, 36 } });        // 512 + 100
    r.block ({ { 0, 37 }, { 300, 38 } });
    CHECK (r.buffer.getMagnitude (0, 512) > 0.1f); // the file plays during the chop
    r.p.stopLiveChop();
    CHECK_FALSE (r.p.isLiveChopping());

    std::map<int, core::SourceRange> byNote;
    for (const auto& c : r.p.getCues().cues())
        byNote[c.playback.midiNote] = c.range;

    REQUIRE (byNote.size() == 3);
    CHECK (byNote[36].start == 612);
    CHECK (byNote[36].end == 1024);
    CHECK (byNote[37].start == 1024);
    CHECK (byNote[37].end == 1324);
    CHECK (byNote[38].start == 1324);
    CHECK (byNote[38].end == testFrames);

    REQUIRE (r.p.undo()); // the whole chop is one step
    CHECK (r.p.getCues().size() == 0);
}

TEST_CASE ("pads play their note and light up", "[plugin][mapping]")
{
    Rig r ("pads.wav");
    const auto id = r.p.addCue ({ 20'000, 30'000 });
    REQUIRE (id);
    r.p.padPressed (36, 1.0f);
    r.block();

    for (int i = 60; i < 512; ++i)
        REQUIRE_THAT (r.buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, 20'000 + i), 1e-5));

    CHECK (r.p.getLastNoteOnTime (36) != 0);
    r.p.padReleased (36);
    r.block();
    r.block(); // 15 ms release = 720 samples
    CHECK (r.p.getVoices().numActiveSlots() == 0);
    r.block();
    CHECK (r.buffer.getMagnitude (0, 512) <= 0.0f);
}

TEST_CASE ("key mode and chromatic cue are applied and saved", "[plugin][mapping][state]")
{
    Rig r ("keys.wav");
    const auto id = r.p.addCue ({ 0, 48'000 });
    REQUIRE (id);
    r.p.setChromaticCue (*id);
    r.p.setKeyMode (core::KeyMode::chromatic);
    r.p.setLayerOnCollision (true);

    r.block ({ { 0, 48 } }); // root is 36: one octave up = double speed
    for (int i = 100; i < 512; ++i)
        REQUIRE_THAT (r.buffer.getSample (0, i), Catch::Matchers::WithinAbs (testSignal (0, 2 * i), 2e-4));

    juce::MemoryBlock state;
    r.p.getStateInformation (state);
    SampleXProcessor q;
    q.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (q.getKeyMode() == core::KeyMode::chromatic);
    CHECK (q.getChromaticCue() == *id);
    CHECK (q.getLayerOnCollision());
}

TEST_CASE ("editor renders the real waveform", "[plugin][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto file = writeTestFile (wav, "gui.wav", 24);
    SampleXProcessor p;
    p.loadFile (file);
    REQUIRE (waitForAsset (p) != nullptr);
    p.addCue ({ 4800, 30000 });
    p.addCue ({ 4800, 12000 });
    const auto sel = p.addCue ({ 20000, 60000 });
    p.addCue ({ 62000, 90000 });
    p.toggleCueLock (*sel);
    p.selectCue (*sel);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    CHECK (image.isValid());

    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath);
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);

        // Midnight edition and 75 % / 200 % scale, for review. Restores the preference afterwards.
        auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
        REQUIRE (ed != nullptr);
        const auto previous = theme::current();
        ed->setEdition (theme::Edition::midnight);
        auto dark = editor->createComponentSnapshot (editor->getLocalBounds());
        juce::File darkOut (outPath.replace (".png", "-midnight.png"));
        darkOut.deleteFile();
        juce::FileOutputStream darkStream (darkOut);
        juce::PNGImageFormat().writeImageToStream (dark, darkStream);
        ed->setEdition (previous);

        for (const float scale : { 0.75f, 2.0f })
        {
            ed->setUiScale (scale);
            CHECK (editor->getWidth() == juce::roundToInt (SampleXEditor::baseWidth * scale));
            auto scaled = editor->createComponentSnapshot (editor->getLocalBounds());
            juce::File scaledOut (outPath.replace (".png", "-" + juce::String (juce::roundToInt (scale * 100)) + ".png"));
            scaledOut.deleteFile();
            juce::FileOutputStream scaledStream (scaledOut);
            juce::PNGImageFormat().writeImageToStream (scaled, scaledStream);
        }

        ed->setUiScale (1.0f);
    }
}

//==============================================================================
namespace
{
    juce::MemoryBlock saveState (SampleXProcessor& p)
    {
        juce::MemoryBlock b;
        p.getStateInformation (b);
        return b;
    }
}

TEST_CASE ("cues, sources and ids survive a project save and reload", "[plugin][state]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto fileA = writeTestFile (wav, "recallA.wav", 24);
    auto fileB = writeTestFile (wav, "recallB.wav", 16);

    SampleXProcessor p;
    p.loadFile (fileA);
    REQUIRE (waitForAsset (p) != nullptr);
    const auto sourceA = p.getActiveSourceId();
    const auto c1 = p.addCue ({ 1000, 5000 });
    const auto c2 = p.addCue ({ 1000, 2000 });  // same start, different end
    const auto c3 = p.addCue ({ 3000, 9000 });  // overlaps c1
    REQUIRE ((c1 && c2 && c3));
    REQUIRE (p.toggleCueLock (*c2));

    p.loadFile (fileB);                          // second source; cues of A must stay
    REQUIRE (waitForAsset (p) != nullptr);
    const auto c4 = p.addCue ({ 0, 48000 });
    REQUIRE (c4);
    CHECK (p.getCues().size() == 4);

    auto pb = p.getCues().find (*c3)->playback;
    pb.mode = core::PlayMode::loopToggle;
    pb.loopDirection = core::LoopDirection::pingPong;
    pb.reverse = true;
    pb.pitchSemitones = -7.0f;
    pb.fineCents = 12.5f;
    pb.gainDb = -3.0f;
    pb.pan = 0.25f;
    pb.chokeGroup = 3;
    pb.midiNote = 64;
    pb.midiChannel = 10;
    pb.loopStart = 4000;
    pb.loopEnd = 8000;
    pb.timeMode = core::TimeMode::sync;
    pb.stretch = 1.5f;
    pb.syncBeats = 8.0f;
    REQUIRE (p.setCuePlayback (*c3, pb));

    const auto state = saveState (p);
    SampleXProcessor r;
    r.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (waitForAsset (r) != nullptr);

    CHECK (r.getCues() == p.getCues());
    CHECK (r.getActiveSourceId() == p.getActiveSourceId());
    CHECK (r.getSources().slots().size() == 2);
    CHECK (r.getCues().find (*c2)->locked);
    CHECK (r.getCues().find (*c1)->source == sourceA);
    CHECK (r.getCues().find (*c3)->playback == pb);

    // Ids keep counting after reload; nothing is reused.
    const auto c5 = r.addCue ({ 10, 20 });
    REQUIRE (c5);
    CHECK (c5->value > c4->value);

    // Saving again produces the same state (stable serialisation).
    SampleXProcessor r2;
    r2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (saveState (r2) == state);
}

TEST_CASE ("undo and redo through the processor", "[plugin][undo]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    SampleXProcessor p;
    p.loadFile (writeTestFile (wav, "undo.wav", 24));
    REQUIRE (waitForAsset (p) != nullptr);

    const auto a = p.addCue ({ 0, 1000 });
    REQUIRE (a);
    CHECK (p.deleteCue (*a));
    CHECK (p.getCues().size() == 0);
    CHECK (p.undo());
    CHECK (p.getCues().find (*a) != nullptr);
    CHECK (p.undo());
    CHECK (p.getCues().size() == 0);
    CHECK_FALSE (p.undo());
    CHECK (p.redo());
    CHECK (p.redo());
    CHECK (p.getCues().size() == 0);

    // Locked cues cannot be deleted.
    const auto b = p.addCue ({ 0, 1000 });
    p.toggleCueLock (*b);
    CHECK_FALSE (p.deleteCue (*b));
}

TEST_CASE ("a missing file can be relinked and its cues stay", "[plugin][state]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::WavAudioFormat wav;
    auto original = writeTestFile (wav, "moved.wav", 24);

    SampleXProcessor p;
    p.loadFile (original);
    REQUIRE (waitForAsset (p) != nullptr);
    const auto cue = p.addCue ({ 100, 200 });
    const auto state = saveState (p);

    auto moved = tempDir().getChildFile ("moved_elsewhere.wav");
    moved.deleteFile();
    REQUIRE (original.moveFileTo (moved));

    SampleXProcessor r;
    r.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    r.pollBackgroundWork();
    REQUIRE (r.getActiveSlot()->status == SourceManager::Status::missing);
    CHECK (r.getCues().find (*cue) != nullptr);          // cue kept while the file is missing
    CHECK (saveState (r) == state);                        // saving does not lose anything

    r.relinkActiveSource (moved);
    REQUIRE (waitForAsset (r) != nullptr);
    CHECK (r.getActiveSlot()->message.isEmpty());         // same audio: no warning
    CHECK (r.getCues().find (*cue)->range == core::SourceRange { 100, 200 });

    // Relinking to different audio (here: mono, shorter) warns.
    auto different = tempDir().getChildFile ("different.wav");
    different.deleteFile();
    {
        juce::AudioBuffer<float> mono (1, 1000);
        mono.clear();
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (different);
        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (w != nullptr);
        w->writeFromAudioSampleBuffer (mono, 0, 1000);
    }
    SampleXProcessor r2;
    r2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    r2.relinkActiveSource (different);
    waitForAsset (r2);
    CHECK (r2.getActiveSlot()->message.contains ("differs"));
}

TEST_CASE ("old state versions are migrated", "[plugin][state]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::ValueTree v2 ("SampleXState");
    v2.setProperty ("version", 2, nullptr);
    v2.setProperty ("sourcePath", "/nonexistent/old.wav", nullptr);
    juce::MemoryBlock block;
    juce::MemoryOutputStream out (block, false);
    v2.writeToStream (out);
    out.flush();

    SampleXProcessor p;
    p.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
    REQUIRE (p.getActiveSlot() != nullptr);
    CHECK (p.getActiveSlot()->ref.path == "/nonexistent/old.wav");
    CHECK (p.getCues().size() == 0);
}

TEST_CASE ("version 3 projects get default playback and chromatic notes", "[plugin][state]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::ValueTree root ("SampleXState");
    root.setProperty ("version", 3, nullptr);
    root.setProperty ("activeSource", 1, nullptr);
    juce::ValueTree sources ("Sources"), src ("Source");
    src.setProperty ("id", 1, nullptr);
    src.setProperty ("path", "/nonexistent/v3.wav", nullptr);
    src.setProperty ("frames", 48000, nullptr);
    sources.appendChild (src, nullptr);
    root.appendChild (sources, nullptr);
    juce::ValueTree cues ("Cues");

    for (int i = 0; i < 3; ++i)
    {
        juce::ValueTree c ("Cue");
        c.setProperty ("id", i + 1, nullptr);
        c.setProperty ("source", 1, nullptr);
        c.setProperty ("start", i * 1000, nullptr);
        c.setProperty ("end", i * 1000 + 500, nullptr);
        cues.appendChild (c, nullptr);
    }

    root.appendChild (cues, nullptr);
    juce::MemoryBlock block;
    juce::MemoryOutputStream out (block, false);
    root.writeToStream (out);
    out.flush();

    SampleXProcessor p;
    p.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
    REQUIRE (p.getCues().size() == 3);
    CHECK (p.getCues().find (core::CueId { 1 })->playback.midiNote == 36);
    CHECK (p.getCues().find (core::CueId { 3 })->playback.midiNote == 38);
    CHECK (p.getCues().find (core::CueId { 2 })->playback.mode == core::PlayMode::gate);
}

TEST_CASE ("state parser survives fuzzed input", "[plugin][state][fuzz]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::Random rng (12345);

    // 1) random bytes
    for (int i = 0; i < 200; ++i)
    {
        juce::MemoryBlock junk (static_cast<size_t> (rng.nextInt (4096) + 1));
        rng.fillBitsRandomly (junk.getData(), junk.getSize());
        CHECK_NOTHROW (StateSerializer::fromBinary (junk.getData(), junk.getSize()));
    }

    // 2) structurally valid trees with hostile values
    for (int i = 0; i < 300; ++i)
    {
        juce::ValueTree root ("SampleXState");
        root.setProperty ("version", rng.nextBool() ? 3 : rng.nextInt(), nullptr);
        root.setProperty ("activeSource", rng.nextInt64(), nullptr);
        juce::ValueTree sources ("Sources"), cues ("Cues");

        for (int s = 0; s < rng.nextInt (5); ++s)
        {
            juce::ValueTree t ("Source");
            t.setProperty ("id", rng.nextInt (4) - 1, nullptr);
            t.setProperty ("path", rng.nextBool() ? juce::var ("/x.wav") : juce::var (rng.nextDouble()), nullptr);
            t.setProperty ("frames", rng.nextInt64(), nullptr);
            t.setProperty ("sampleRate", rng.nextDouble() * 1e7 - 1e6, nullptr);
            t.setProperty ("channels", rng.nextInt(), nullptr);
            sources.appendChild (t, nullptr);
        }

        for (int c = 0; c < rng.nextInt (20); ++c)
        {
            juce::ValueTree t (rng.nextInt (10) == 0 ? "Bogus" : "Cue");
            t.setProperty ("id", rng.nextInt (8) - 2, nullptr);
            t.setProperty ("source", rng.nextInt (4) - 1, nullptr);
            t.setProperty ("start", rng.nextInt64(), nullptr);
            t.setProperty ("end", rng.nextBool() ? juce::var (rng.nextInt64()) : juce::var ("text"), nullptr);
            t.setProperty ("name", juce::String::repeatedString ("x", rng.nextInt (1000)), nullptr);
            t.setProperty ("colour", rng.nextInt64(), nullptr);
            cues.appendChild (t, nullptr);
        }

        root.appendChild (sources, nullptr);
        root.appendChild (cues, nullptr);

        const auto parsed = StateSerializer::fromValueTree (root);
        REQUIRE (parsed.has_value());

        for (const auto& c : parsed->cues.cues())
        {
            REQUIRE (c.id.isValid());
            REQUIRE (c.range.start >= 0);
            REQUIRE (c.range.end > c.range.start);
            REQUIRE (c.name.size() <= 256);
        }

        // Feeding it to a processor must not crash either.
        SampleXProcessor p;
        const auto bin = StateSerializer::toBinary (*parsed);
        p.setStateInformation (bin.getData(), static_cast<int> (bin.getSize()));
        p.pollBackgroundWork();
    }
}

TEST_CASE ("text colours meet WCAG AA contrast in both editions", "[plugin][gui][design]")
{
    for (const auto edition : { theme::Edition::heritage, theme::Edition::midnight })
    {
        const auto& p = theme::paletteFor (edition);
        INFO ("edition " << static_cast<int> (edition));
        CHECK (theme::contrastRatio (p.textGraphite, p.chassisIvory) >= 4.5);
        CHECK (theme::contrastRatio (p.textMuted, p.chassisIvory) >= 4.5);
        CHECK (theme::contrastRatio (p.textOnDark, p.panelGraphite) >= 4.5);
        CHECK (theme::contrastRatio (p.textOnDark, p.displayLcd) >= 4.5);
        CHECK (theme::contrastRatio (p.textOnDarkMuted, p.panelGraphite) >= 4.5);
        CHECK (theme::contrastRatio (p.padText, p.padIvory) >= 4.5);
        CHECK (theme::contrastRatio (p.displayLcd, p.cueTeal) >= 4.5); // cue tags: dark text on cue colour
        CHECK (theme::contrastRatio (p.displayLcd, p.cueSage) >= 4.5);
    }
}

TEST_CASE ("overlapping cues get separate lanes", "[plugin][gui]")
{
    core::Cue a, b, c, d;
    a.range = { 0, 100 };
    b.range = { 50, 150 };   // overlaps a
    c.range = { 100, 200 };  // fits after a
    d.range = { 60, 70 };    // overlaps a and b
    std::vector<const core::Cue*> sorted { &a, &b, &d, &c };
    const auto lanes = WaveformView::assignLanes (sorted);
    CHECK (lanes == std::vector<int> { 0, 1, 2, 0 });
}

//==============================================================================
namespace
{
    /** Stereo WAV with decaying noise hits at the given frames, silence before the first. */
    juce::File writeHitsFile (const juce::String& name, const std::vector<int>& hits, int frames)
    {
        auto file = tempDir().getChildFile (name);
        file.deleteFile();
        juce::AudioBuffer<float> buf (2, frames);
        buf.clear();
        juce::Random rng (7);

        for (const auto h : hits)
            for (int i = 0; h + i < frames && i < 9600; ++i)
            {
                const auto env = static_cast<float> (std::exp (-i / (testRate * 0.03)));
                const float v = 0.7f * env * (rng.nextFloat() * 2.0f - 1.0f);
                buf.addSample (0, h + i, v);
                buf.addSample (1, h + i, v);
            }

        juce::WavAudioFormat wav;
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        REQUIRE (stream->openedOk());
        const auto options = juce::AudioFormatWriterOptions{}.withSampleRate (testRate).withNumChannels (2).withBitsPerSample (24);
        std::unique_ptr<juce::OutputStream> out (std::move (stream));
        auto writer = wav.createWriterFor (out, options);
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (buf, 0, frames));
        return file;
    }
}

TEST_CASE ("SmartCut turns detected hits into cues as one undo step", "[plugin][smartcut]")
{
    juce::ScopedJuceInitialiser_GUI init;
    const std::vector<int> hits { 6000, 18000, 30000, 42000 };
    SampleXProcessor p;
    p.prepareToPlay (testRate, 512);
    p.loadFile (writeHitsFile ("hits.wav", hits, 54000));
    REQUIRE (waitForAsset (p) != nullptr);

    SampleXProcessor::SmartCutRequest request;
    const auto cuts = p.analyseSmartCut (request);
    REQUIRE (cuts.size() == hits.size());
    for (size_t i = 0; i < hits.size(); ++i)
    {
        CHECK (cuts[i] <= hits[i]);                                  // never inside the attack
        CHECK (cuts[i] >= hits[i] - static_cast<int> (testRate * 0.002)); // at most 2 ms early
    }

    // The silent lead-in is left out: four cues, one per hit, on consecutive free notes.
    const auto made = p.applySmartCut (p.smartCutRange (request), cuts, true);
    CHECK (made == 4);
    REQUIRE (p.getCues().cues().size() == 4);

    std::vector<int> notes;
    for (const auto& c : p.getCues().cues())
        notes.push_back (c.playback.midiNote);
    CHECK (notes == std::vector<int> { 36, 37, 38, 39 });
    CHECK (p.getCues().cues().back().range.end == 54000);

    // One undo step removes all of them.
    CHECK (p.undo());
    CHECK (p.getCues().cues().empty());
    CHECK (p.redo());
    CHECK (p.getCues().cues().size() == 4);
}

TEST_CASE ("SmartCut equal slices and beat grid work on a selection", "[plugin][smartcut]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.prepareToPlay (testRate, 512);
    p.loadFile (writeHitsFile ("grid.wav", { 0 }, 96000));
    REQUIRE (waitForAsset (p) != nullptr);

    SampleXProcessor::SmartCutRequest eq;
    eq.mode = SampleXProcessor::SmartCutMode::equal;
    eq.slices = 4;
    eq.range = core::SourceRange { 8000, 48000 };
    CHECK (p.analyseSmartCut (eq) == std::vector<core::SamplePosition> { 18000, 28000, 38000 });
    CHECK (p.applySmartCut (p.smartCutRange (eq), p.analyseSmartCut (eq)) == 4);

    // Without a host the beat grid uses 120 BPM: one beat = 0.5 s.
    SampleXProcessor::SmartCutRequest beats;
    beats.mode = SampleXProcessor::SmartCutMode::beats;
    beats.beats = 1.0;
    const auto beatCuts = p.analyseSmartCut (beats);
    const auto beat = static_cast<core::SamplePosition> (testRate * 0.5);
    REQUIRE (! beatCuts.empty());
    CHECK (beatCuts[0] == beat);

    // A range past the end is clipped to the file.
    SampleXProcessor::SmartCutRequest outside = eq;
    outside.range = core::SourceRange { 90000, 200000 };
    CHECK (p.smartCutRange (outside).end == 96000);
}

TEST_CASE ("editor shows the SmartCut panel and its preview", "[plugin][gui][smartcut]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeHitsFile ("guicut.wav", { 4000, 14000, 24000, 34000, 44000, 54000, 64000, 74000 }, 90000));
    REQUIRE (waitForAsset (p) != nullptr);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);

    ed->toggleSmartCut();
    CHECK (ed->getSmartCutPanel().isOpen());
    CHECK (ed->getSmartCutPanel().getCuts().size() == 8);
    CHECK (p.smartCutSlices (p.smartCutRange ({}), ed->getSmartCutPanel().getCuts(), true).size() == 8);
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    CHECK (image.isValid());

    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath.replace (".png", "-smartcut.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }

    ed->getSmartCutPanel().applyNow();
    CHECK_FALSE (ed->getSmartCutPanel().isOpen());
    CHECK (p.getCues().cues().size() == 8);
}

//==============================================================================
TEST_CASE ("cues can be moved and resized after creation, one undo step per drag", "[plugin][cues]")
{
    Rig r ("move.wav");
    const auto id = r.p.addCue ({ 1000, 3000 });
    REQUIRE (id);
    auto pb = r.p.getCues().find (*id)->playback;
    pb.loopStart = 1500;
    pb.loopEnd = 2500;
    REQUIRE (r.p.setCuePlayback (*id, pb));

    // A drag: many intermediate positions, one undo step.
    r.p.beginCueEditGesture();
    for (int step = 1; step <= 10; ++step)
        r.p.setCueRange (*id, { 1000 + step * 100, 3000 + step * 100 });
    r.p.endCueEditGesture();

    const auto* c = r.p.getCues().find (*id);
    CHECK (c->range.start == 2000);
    CHECK (c->range.end == 4000);
    CHECK (c->playback.loopStart == 2500); // loop moved with the cue
    CHECK (c->playback.loopEnd == 3500);

    CHECK (r.p.undo());
    CHECK (r.p.getCues().find (*id)->range.start == 1000);
    CHECK (r.p.redo());

    // Resizing keeps loop points where they are.
    REQUIRE (r.p.setCueRange (*id, { 2200, 4000 }));
    CHECK (r.p.getCues().find (*id)->playback.loopStart == 2500);

    // Locked cues do not move; invalid ranges are refused.
    REQUIRE (r.p.toggleCueLock (*id));
    CHECK_FALSE (r.p.setCueRange (*id, { 0, 500 }));
    REQUIRE (r.p.toggleCueLock (*id));
    CHECK_FALSE (r.p.setCueRange (*id, { 500, 500 }));
}

TEST_CASE ("computer keys play pads and can be reassigned", "[plugin][mapping][keys]")
{
    Rig r ("keys.wav");
    const auto id = r.p.addCue ({ 1000, 20000 }); // first cue: note 36 = pad 1
    REQUIRE (id);
    REQUIRE (r.p.getCues().find (*id)->playback.midiNote == 36);

    PadGrid pads (r.p);
    CHECK (pads.getKeys()[0] == 'z');

    CHECK (pads.handleKeyPress (juce::KeyPress ('z', {}, 'z')));
    r.block();
    CHECK (r.buffer.getMagnitude (0, 512) > 0.05f);

    // Unknown keys and Cmd shortcuts are not taken.
    CHECK_FALSE (pads.handleKeyPress (juce::KeyPress ('k', {}, 'k')));
    CHECK_FALSE (pads.handleKeyPress (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 'z')));

    // Assign "k" to pad 1: it leaves its old key.
    pads.beginKeyAssignment (0);
    bool changed = false;
    pads.onKeysChanged = [&changed] { changed = true; };
    CHECK (pads.handleKeyPress (juce::KeyPress ('k', {}, 'k')));
    CHECK (changed);
    CHECK (pads.getKeys()[0] == 'k');

    // A key used by another pad moves: assign "x" (pad 2) to pad 1.
    pads.beginKeyAssignment (0);
    pads.handleKeyPress (juce::KeyPress ('x', {}, 'x'));
    CHECK (pads.getKeys()[0] == 'x');
    CHECK (pads.getKeys()[1] == 0);

    // Saved as text and read back; damaged text falls back to the default.
    CHECK (PadGrid::keysFromString (PadGrid::keysToString (pads.getKeys())) == pads.getKeys());
    CHECK (PadGrid::keysFromString ("nonsense") == PadGrid::defaultKeys());
}

TEST_CASE ("Heritage cues play their print and survive save and reload", "[plugin][heritage][state]")
{
    Rig r ("heritage.wav");
    const auto id = r.p.addCue ({ 0, 24000 });
    REQUIRE (id);
    auto pb = r.p.getCues().find (*id)->playback;
    pb.heritage = core::heritage::preset (core::HeritageModel::h1200);
    pb.heritage.driveDb = 6.0f;
    REQUIRE (r.p.setCuePlayback (*id, pb));

    CHECK (r.p.isHeritageRendering (*id));
    const auto deadline = juce::Time::getMillisecondCounter() + 10'000u;
    while ((r.p.isHeritageBusy() || r.p.isHeritageRendering (*id)) && juce::Time::getMillisecondCounter() < deadline)
    {
        r.p.pollBackgroundWork();
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    CHECK_FALSE (r.p.isHeritageRendering (*id));

    r.block ({ { 0, 36 } });
    CHECK (r.buffer.getMagnitude (0, 512) > 0.01f);

    // The cursor is reported in source frames of the original file.
    bool cursorOnSource = false;
    for (int i = 0; i < core::VoiceEngine::numSlots; ++i)
        if (const auto cur = r.p.getVoices().getCursor (i); cur.position >= 0.0)
            cursorOnSource = cur.source == r.p.getActiveSourceId().value && cur.position < 24000.0;
    CHECK (cursorOnSource);

    juce::MemoryBlock state;
    r.p.getStateInformation (state);
    SampleXProcessor q;
    q.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    q.pollBackgroundWork();
    REQUIRE (q.getCues().cues().size() == 1);
    const auto& h = q.getCues().cues().front().playback.heritage;
    CHECK (h.model == core::HeritageModel::h1200);
    CHECK_THAT (h.rate, Catch::Matchers::WithinAbs (26040.0, 1e-6));
    CHECK (h.dac == core::HeritageDac::dropSample);
    CHECK_THAT (h.driveDb, Catch::Matchers::WithinAbs (6.0, 1e-6));
}

TEST_CASE ("editor Heritage panel sets a machine on the selected cue", "[plugin][gui][heritage]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeHitsFile ("guiher.wav", { 4000, 24000, 44000, 64000 }, 90000));
    REQUIRE (waitForAsset (p) != nullptr);
    const auto id = p.addCue ({ 3900, 23900 });
    REQUIRE (id);
    p.selectCue (*id);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);

    ed->toggleHeritage();
    REQUIRE (ed->getHeritagePanel().isOpen());
    ed->getHeritagePanel().chooseModel (core::HeritageModel::h60);
    CHECK (p.getCues().find (*id)->playback.heritage.model == core::HeritageModel::h60);
    CHECK (p.getCues().find (*id)->playback.heritage.quantizer == core::HeritageQuantizer::nonlinear);

    // One undo step brings the cue back to clean.
    CHECK (p.undo());
    CHECK_FALSE (p.getCues().find (*id)->playback.heritage.isActive());
    CHECK (p.redo());

    const auto deadline = juce::Time::getMillisecondCounter() + 10'000u;
    while (p.isHeritageBusy() && juce::Time::getMillisecondCounter() < deadline)
    {
        p.pollBackgroundWork();
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    p.pollBackgroundWork();
    ed->getHeritagePanel().refresh();

    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    CHECK (image.isValid());

    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath.replace (".png", "-heritage.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
}

TEST_CASE ("global pitch parameters are saved, zoom and drops work", "[plugin][global][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    juce::WavAudioFormat wav;
    const auto file = writeTestFile (wav, "zoom.wav", 24);
    p.loadFile (file);
    REQUIRE (waitForAsset (p) != nullptr);

    *p.globalPitch = 5.0f;
    *p.globalFine = -12.0f;
    juce::MemoryBlock state;
    p.getStateInformation (state);
    SampleXProcessor q;
    q.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    q.pollBackgroundWork();
    CHECK_THAT (q.globalPitch->get(), Catch::Matchers::WithinAbs (5.0, 1e-4));
    CHECK_THAT (q.globalFine->get(), Catch::Matchers::WithinAbs (-12.0, 1e-4));

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);

    // Drops: plain paths and file:// URLs (as some hosts send them); other files are ignored.
    CHECK (ed->audioFilesIn ({ file.getFullPathName() }).size() == 1);
    CHECK (ed->audioFilesIn ({ juce::URL (file).toString (false) }).size() == 1);
    CHECK (ed->audioFilesIn ({ "/nonexistent/file.wav", "hello" }).isEmpty());
    CHECK (ed->isInterestedInTextDrag (juce::URL (file).toString (false)));

    WaveformView view (p);
    view.setSize (1000, 300);
    view.zoomToFit();
    const auto whole = view.getViewRange();
    CHECK (whole.length() == testFrames);
    view.zoomBy (4.0);
    CHECK (view.getViewRange().length() == testFrames / 4);
    view.zoomBy (0.25);
    CHECK (view.getViewRange().length() == testFrames);
}

//==============================================================================
namespace
{
    /** Two bars of a synthetic drum loop (sine kick with pitch drop, noise snare, high-passed
        noise hat) at 96 BPM, 44.1 kHz stereo. A test signal, not a recording. */
    juce::File writeDrumLoop (const juce::String& name)
    {
        constexpr double rate = 44100.0, pi = 3.14159265358979323846;
        const double beat = 60.0 / 96.0 * rate;
        const int len = static_cast<int> (beat * 8.0);
        juce::AudioBuffer<float> buf (2, len);
        buf.clear();
        std::uint32_t seed = 7;
        auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float> (seed >> 8) / 8388608.0f - 1.0f; };

        auto add = [&] (int at, int length, auto&& sample)
        {
            for (int i = 0; i < length && at + i < len; ++i)
            {
                const float v = sample (static_cast<double> (i) / rate, i);
                buf.addSample (0, at + i, v);
                buf.addSample (1, at + i, v);
            }
        };
        auto kick = [&] (int at, float g)
        {
            double phase = 0.0;
            add (at, static_cast<int> (rate * 0.35), [&] (double t, int)
            {
                phase += 2.0 * pi * (50.0 + 90.0 * std::exp (-t / 0.03)) / rate;
                return g * static_cast<float> (std::min (1.0, (0.35 - t) / 0.05) * std::exp (-t / 0.12) * std::sin (phase));
            });
        };
        auto snare = [&] (int at)
        {
            float lp = 0.0f;
            add (at, static_cast<int> (rate * 0.25), [&] (double t, int)
            {
                const float w = noise();
                lp += 0.35f * (w - lp);
                const auto body = static_cast<float> (0.25 * std::sin (2.0 * pi * 190.0 * t) * std::exp (-t / 0.04));
                return 0.7f * static_cast<float> (std::min (1.0, (0.25 - t) / 0.05)) * (static_cast<float> (std::exp (-t / 0.07)) * (0.15f * w + 1.6f * lp) + body);
            });
        };
        auto hat = [&] (int at)
        {
            float p1 = 0.0f, p2 = 0.0f;
            add (at, static_cast<int> (rate * 0.08), [&] (double t, int)
            {
                const float w = noise(), hp = w - 2.0f * p1 + p2;
                p2 = p1;
                p1 = w;
                return 0.2f * hp * static_cast<float> (std::exp (-t / 0.015));
            });
        };

        for (int b = 0; b < 8; ++b)
        {
            const int at = static_cast<int> (std::lround (beat * b)), off = static_cast<int> (beat * 0.5);
            if (b % 2 == 0) kick (at, 0.9f); else snare (at);
            if (b % 4 == 2) kick (at + off, 0.7f); else hat (at + off);
        }

        auto file = tempDir().getChildFile (name);
        file.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        REQUIRE (stream->openedOk());
        std::unique_ptr<juce::OutputStream> out (std::move (stream));
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (buf, 0, len));
        return file;
    }
}

TEST_CASE ("Flip turns a drum loop into a kit on the pads in one undo step", "[plugin][flip][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("flip_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);

    // A cue already on pad 1 of bank A is replaced; a locked one keeps pad 2.
    const auto old = p.addCue ({ 0, 1000 });
    REQUIRE (old);
    const auto locked = p.addCue ({ 2000, 3000 });
    REQUIRE (locked);
    REQUIRE (p.getCues().find (*old)->playback.midiNote == 36);
    p.toggleCueLock (*locked);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);

    auto& flip = ed->getFlipPanel();
    flip.analyseSynchronously();
    REQUIRE (flip.getAnalysis().has_value());
    CHECK (flip.getAnalysis()->drumLoop);
    CHECK (std::abs (flip.getAnalysis()->bpm - 96.0) < 1.0);

    flip.setSeed (5);
    flip.setAlgorithm (core::FlipAlgorithm::drumKit);
    REQUIRE (flip.generate() == FlipPanel::numConcepts);
    const int made = flip.applyConcept (0);
    INFO (flip.getSummary());
    CHECK (made >= 8);

    CHECK (p.getCues().find (*old) == nullptr);
    REQUIRE (p.getCues().find (*locked) != nullptr);
    CHECK (p.getCues().find (*locked)->playback.midiNote == 37);
    CHECK (p.getCues().find (*locked)->locked);
    for (const auto& c : p.getCues().cues())
        if (c.id != *locked)
            CHECK (c.playback.midiNote != 37);

    int kicks = 0, hats = 0;
    for (const auto& c : p.getCues().cues())
    {
        if (c.id != *locked && c.playback.midiNote >= 36 && c.playback.midiNote < 40)
        {
            CHECK (juce::String (c.name).startsWith ("KICK"));
            ++kicks;
        }
        if (c.playback.midiNote >= 44 && c.playback.midiNote < 48)
        {
            CHECK (c.playback.chokeGroup == 1);
            ++hats;
        }
    }
    CHECK (kicks >= 1); // pad 2 is locked; the loop has two different kicks
    CHECK (hats >= 2);

    // Pad 1 plays the kick.
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    p.prepareToPlay (44100.0, 512);
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, 1.0f), 0);
    p.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 0, 512) > 0.05f);

    // Full level: soft notes play loud.
    p.setFullLevel (true);
    CHECK (p.getFullLevel());

    // One undo step restores the old pad layout.
    CHECK (p.undo());
    CHECK (p.getCues().find (*old) != nullptr);
    CHECK (p.getCues().find (*old)->playback.midiNote == 36);
    CHECK (p.redo());

    // Master effects are parameters and are saved.
    *p.fxTape = 0.4f;
    *p.fxFilter = -0.5f;
    juce::MemoryBlock state;
    p.getStateInformation (state);
    SampleXProcessor q;
    q.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    q.pollBackgroundWork();
    CHECK_THAT (q.fxTape->get(), Catch::Matchers::WithinAbs (0.4, 1e-4));
    CHECK_THAT (q.fxFilter->get(), Catch::Matchers::WithinAbs (-0.5, 1e-4));

    // Select a pad cue so the snapshot shows the selection, the S/E flags and the parameters.
    for (const auto& c : p.getCues().cues())
        if (c.playback.midiNote == 40)
            p.selectCue (c.id);
    ed->refreshControls();
    ed->toggleFlip();
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    CHECK (image.isValid());

    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath.replace (".png", "-flip.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
    p.releaseResources();
}

TEST_CASE ("whole sample plays, recordings and cue loops export for Suno", "[plugin][export][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("export_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);
    p.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    // Play the whole sample: sound until stopped or the end.
    p.startPreview();
    CHECK (p.isPreviewing());
    float level = 0.0f;
    for (int b = 0; b < 20; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        level = std::max (level, buffer.getMagnitude (0, 0, 512));
    }
    p.pollBackgroundWork();
    CHECK (level > 0.05f);
    CHECK (p.isPreviewing());
    p.stopPreview();
    CHECK_FALSE (p.isPreviewing());

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);
    auto& flip = ed->getFlipPanel();
    flip.analyseSynchronously();
    flip.setSeed (3);
    flip.setAlgorithm (core::FlipAlgorithm::drumKit);
    REQUIRE (flip.generate() == FlipPanel::numConcepts);
    REQUIRE (flip.applyConcept (0) >= 8);

    // Record two seconds of pad playing.
    REQUIRE (p.startRecording());
    for (int b = 0; b < 172; ++b)
    {
        buffer.clear();
        midi.clear();
        if (b % 20 == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 36 + (b / 20) % 8, 1.0f), 0);
        if (b % 20 == 10)
            midi.addEvent (juce::MidiMessage::noteOff (1, 36 + (b / 20) % 8), 0);
        p.processBlock (buffer, midi);
    }
    p.stopRecording();
    CHECK (p.getRecorder().getFile().existsAsFile());
    CHECK (p.getRecorder().droppedSamples() == 0);
    CHECK (std::abs (p.getRecorder().secondsRecorded() - 172.0 * 512.0 / 44100.0) < 0.01);

    auto& exp = ed->getExportPanel();
    ed->toggleExport();
    REQUIRE (exp.isOpen());
    exp.setSource (ExportPanel::Source::recording);
    const auto take = exp.exportNow();
    INFO (exp.getStatus());
    REQUIRE (take.existsAsFile());
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (take.createInputStream().release(), true));
        REQUIRE (r != nullptr);
        const double seconds = static_cast<double> (r->lengthInSamples) / r->sampleRate;
        CHECK (seconds >= 6.0);   // a short take is repeated up to Suno's minimum
        CHECK (seconds <= 60.0);
        CHECK (r->bitsPerSample == 24);
        CHECK (r->numChannels == 2);
    }

    // The selected cue, rendered as a loop.
    for (const auto& c : p.getCues().cues())
        if (c.playback.midiNote == 36)
            p.selectCue (c.id);
    exp.setSource (ExportPanel::Source::cueLoop);
    const auto loop = exp.exportNow();
    INFO (exp.getStatus());
    REQUIRE (loop.existsAsFile());
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (loop.createInputStream().release(), true));
        REQUIRE (r != nullptr);
        const double seconds = static_cast<double> (r->lengthInSamples) / r->sampleRate;
        CHECK (seconds >= 6.0);
        CHECK (seconds <= 9.0);
        juce::AudioBuffer<float> audio (2, static_cast<int> (r->lengthInSamples));
        r->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        CHECK (audio.getMagnitude (0, 0, audio.getNumSamples()) > 0.85f); // normalised to -1 dBFS
    }

    ed->refreshControls();
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath.replace (".png", "-export.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }

    take.deleteFile();
    loop.deleteFile();
    p.getRecorder().getFile().deleteFile();
    p.releaseResources();
}


TEST_CASE ("Source DNA, hold-press-play mapping and resampling", "[plugin][sourcedna][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("dna_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);
    p.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    auto previewRms = [&]
    {
        p.startPreview();
        double sum = 0.0;
        for (int b = 0; b < 120; ++b)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
            for (int i = 0; i < 512; ++i)
                sum += static_cast<double> (buffer.getSample (0, i)) * buffer.getSample (0, i);
        }
        p.stopPreview();
        buffer.clear();
        p.processBlock (buffer, midi);
        p.pollBackgroundWork();
        return 10.0 * std::log10 (sum / (120.0 * 512.0) + 1e-20);
    };

    const double clean = previewRms();

    core::MediaDna dna;
    dna.type = core::MediaType::cassette;
    dna.noise = 0.3f;
    p.setMediaDna (dna);
    for (int i = 0; i < 400 && p.isMediaRendering(); ++i)
    {
        juce::Thread::sleep (10);
        p.pollBackgroundWork();
    }
    p.pollBackgroundWork();
    REQUIRE_FALSE (p.isMediaRendering());
    const double tape = previewRms();
    p.setMediaCompare (true);
    const double ab = previewRms();
    p.setMediaCompare (false);
    INFO ("clean " << clean << " dB, cassette " << tape << " dB, A/B " << ab << " dB");
    CHECK (std::abs (tape - clean) < 1.5); // level matched
    CHECK (std::abs (ab - clean) < 0.01);  // A/B plays the original

    // Saved with the project.
    {
        juce::MemoryBlock state;
        p.getStateInformation (state);
        SampleXProcessor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        restored.pollBackgroundWork();
        CHECK (restored.getMediaDna().type == core::MediaType::cassette);
        CHECK (std::abs (restored.getMediaDna().noise - 0.3f) < 1e-6f);
    }

    // Hold. Press. Play.: the next note (here MIDI channel 3) makes the cue and is consumed.
    for (int b = 0; b < 40; ++b) // let the preview's release end
    {
        buffer.clear();
        p.processBlock (buffer, midi);
    }
    p.armCreate ({ 4410, 22050 });
    REQUIRE (p.isCreateArmed());
    buffer.clear();
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (3, 50, 1.0f), 0);
    p.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 0, 512) < 1e-6f); // consumed, not played
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (3, 50), 0);
    p.processBlock (buffer, midi);
    p.pollBackgroundWork();
    CHECK_FALSE (p.isCreateArmed());
    const core::Cue* made = nullptr;
    for (const auto& c : p.getCues().cues())
        if (c.playback.midiNote == 50)
            made = &c;
    REQUIRE (made != nullptr);
    CHECK (made->playback.midiChannel == 3);
    CHECK (made->range.start == 4410);
    CHECK (made->range.end == 22050);
    CHECK (made->playback.mode == core::PlayMode::gate);
    CHECK (p.getMappingMessage().first.contains ("note 50"));
    const auto madeId = made->id;

    // The next press plays it.
    float level = 0.0f;
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (3, 50, 1.0f), 0);
    for (int b = 0; b < 10; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        midi.clear();
        level = std::max (level, buffer.getMagnitude (0, 0, 512));
    }
    CHECK (level > 0.01f);
    midi.addEvent (juce::MidiMessage::noteOff (3, 50), 0);
    p.processBlock (buffer, midi);
    midi.clear();

    // Mapping a used note is reported, never silent.
    p.armCreate ({ 30000, 40000 });
    midi.addEvent (juce::MidiMessage::noteOn (3, 50, 1.0f), 0);
    p.processBlock (buffer, midi);
    midi.clear();
    p.pollBackgroundWork();
    CHECK (p.getMappingMessage().first.contains ("Taken from 1 other cue"));
    CHECK (p.undo());
    CHECK (p.getCues().find (madeId)->playback.midiNote == 50);

    // RESAMPLE: the cue as it sounds becomes a new sample; the original stays.
    const auto before = p.getSources().slots().size();
    const auto file = p.resampleCue (madeId);
    REQUIRE (file.existsAsFile());
    CHECK (p.getSources().slots().size() == before + 1);
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (file.createInputStream().release(), true));
        REQUIRE (r != nullptr);
        const double seconds = static_cast<double> (r->lengthInSamples) / r->sampleRate;
        CHECK (seconds > 0.35);  // the 0.4 s region plus release
        CHECK (seconds < 0.6);
    }

    // Panels for review.
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);
    p.setActiveSource (p.getSources().slots().front()->ref.id);
    p.selectCue (madeId);
    ed->refreshControls();
    ed->toggleSourceDna();
    REQUIRE (ed->getSourceDnaPanel().isOpen());
    auto shot = [&] (const char* suffix)
    {
        ed->refreshControls();
        auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        CHECK (image.isValid());
        if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
        {
            juce::File out (outPath.replace (".png", suffix));
            out.deleteFile();
            juce::FileOutputStream stream (out);
            juce::PNGImageFormat().writeImageToStream (image, stream);
        }
    };
    shot ("-sourcedna.png");
    ed->getSourceDnaPanel().close();
    ed->toggleMore();
    shot ("-more.png");
    ed->toggleFx();
    shot ("-fx.png");

    file.deleteFile();
    p.releaseResources();
}

TEST_CASE ("pads swap, duplicate, take dropped audio and batch edit", "[plugin][pads]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("pads_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);

    const auto a = p.addCueOnNote ({ 0, 10000 }, 36);
    const auto b = p.addCueOnNote ({ 20000, 30000 }, 37);
    REQUIRE (a.has_value());
    REQUIRE (b.has_value());
    auto noteOf = [&] (core::CueId id) { return p.getCues().find (id)->playback.midiNote; };

    // Swap: one undo step, both directions.
    REQUIRE (p.swapPads (36, 37));
    CHECK (noteOf (*a) == 37);
    CHECK (noteOf (*b) == 36);
    REQUIRE (p.undo());
    CHECK (noteOf (*a) == 36);
    CHECK (noteOf (*b) == 37);

    // Swap onto an empty pad moves the cue.
    REQUIRE (p.swapPads (36, 40));
    CHECK (noteOf (*a) == 40);
    REQUIRE (p.undo());

    // Duplicate onto an occupied pad: new cue with the same range and settings, the old one is
    // never lost silently (it is unmapped with a message, and undo brings it back).
    const auto before = p.getCues().size();
    REQUIRE (p.duplicatePad (36, 37));
    CHECK (p.getCues().size() == before + 1);
    const auto copy = p.getSelectedCue();
    REQUIRE (copy != *a);
    CHECK (p.getCues().find (copy)->range == p.getCues().find (*a)->range);
    CHECK (noteOf (copy) == 37);
    CHECK (noteOf (*a) == 36);
    CHECK (noteOf (*b) == -1);
    CHECK (p.getMappingMessage().first.contains ("Taken from 1 other cue"));
    REQUIRE (p.undo());
    CHECK (p.getCues().size() == before);
    CHECK (noteOf (*b) == 37);

    // Batch edit: one undo step, locked cues stay as they are.
    const auto c = p.addCueOnNote ({ 40000, 50000 }, 38);
    REQUIRE (c.has_value());
    REQUIRE (p.toggleCueLock (*c));
    CHECK (p.applyToCues ({ *a, *b, *c }, [] (core::CuePlayback& pb) { pb.gainDb = -6.0f; }) == 2);
    CHECK (std::abs (p.getCues().find (*a)->playback.gainDb - (-6.0f)) < 1e-4f);
    CHECK (std::abs (p.getCues().find (*b)->playback.gainDb - (-6.0f)) < 1e-4f);
    CHECK (std::abs (p.getCues().find (*c)->playback.gainDb - (0.0f)) < 1e-4f);
    REQUIRE (p.undo());
    CHECK (std::abs (p.getCues().find (*a)->playback.gainDb - (0.0f)) < 1e-4f);
    CHECK (std::abs (p.getCues().find (*b)->playback.gainDb - (0.0f)) < 1e-4f);

    // Audio dropped on a pad: the whole file lands on that note once decoded.
    const auto file = writeDrumLoop ("pads_drop.wav");
    const auto sourcesBefore = p.getSources().slots().size();
    p.loadFileToPad (file, 45);
    CHECK (p.getSources().slots().size() == sourcesBefore + 1);
    bool mapped = false;
    for (int i = 0; i < 500 && ! mapped; ++i)
    {
        juce::Thread::sleep (10);
        p.pollBackgroundWork();
        for (const auto& cue : p.getCues().cues())
            if (cue.playback.midiNote == 45)
            {
                mapped = true;
                CHECK (cue.range.start == 0);
                CHECK (cue.range.end == p.getSources().slots().back()->asset->lengthInFrames());
            }
    }
    CHECK (mapped);
}

TEST_CASE ("Flip Studio: four concepts, preview without touching the pads, lock, partial apply, MIDI", "[plugin][flip][gui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("studio_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);
    p.prepareToPlay (44100.0, 512);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<SampleXEditor*> (editor.get());
    REQUIRE (ed != nullptr);
    editor->setSize (SampleXEditor::baseWidth, SampleXEditor::baseHeight);
    auto& flip = ed->getFlipPanel();
    flip.analyseSynchronously();
    flip.setSeed (9);
    flip.setVibe (core::FlipVibe::boomBap);
    REQUIRE (flip.generate() == FlipPanel::numConcepts);
    const auto& concepts = flip.getConcepts();
    REQUIRE (concepts.size() == 4);
    std::vector<juce::String> titles;
    for (const auto& c : concepts)
    {
        CHECK (juce::String (c.title).startsWith ("Boom Bap"));
        CHECK_FALSE (juce::String (c.title).containsIgnoreCase ("AI"));
        titles.push_back (c.title);
    }

    // Preview: the render has sound and the pads stay empty.
    const auto cuesBefore = p.getCues().size();
    double rate = 0.0;
    const auto render = p.renderFlip (concepts[0], 0.5, rate);
    CHECK (render.getNumSamples() > static_cast<int> (rate * 0.5));
    CHECK (render.getMagnitude (0, 0, render.getNumSamples()) > 0.05f);
    flip.previewConcept (0);
    CHECK (p.isFlipPreviewing());
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int b = 0; b < 40; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        peak = std::max (peak, buffer.getMagnitude (0, 0, 512));
    }
    CHECK (peak > 0.02f);
    CHECK (p.getCues().size() == cuesBefore);
    p.stopFlipPreview();

    // Lock concept 2, generate again: it stays, the others are new.
    const auto lockedTitle = concepts[1].title;
    const auto lockedFirst = concepts[1].cues.front().range;
    flip.toggleLock (1);
    REQUIRE (flip.generate() == 4);
    CHECK (flip.getConcepts()[1].title == lockedTitle);
    CHECK (flip.getConcepts()[1].cues.front().range == lockedFirst);

    // Partial apply: only checked pads, one undo step.
    const auto& c1 = flip.getConcepts()[1];
    REQUIRE (c1.cues.size() >= 3);
    for (const auto& c : c1.cues)
        flip.setPadChecked (1, c.pad, false);
    flip.setPadChecked (1, c1.cues[0].pad, true);
    flip.setPadChecked (1, c1.cues[1].pad, true);
    CHECK (flip.applyConcept (1, true) == 2);
    CHECK (p.getCues().size() == cuesBefore + 2);
    REQUIRE (p.undo());
    CHECK (p.getCues().size() == cuesBefore);
    CHECK (flip.applyConcept (1) == static_cast<int> (c1.cues.size()));

    // MIDI pattern: each pad once, on the bank's notes.
    const auto file = flip.exportMidi (1);
    REQUIRE (file.existsAsFile());
    juce::MidiFile mf;
    juce::FileInputStream in (file);
    REQUIRE (mf.readFrom (in));
    int notes = 0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (const auto* e : *mf.getTrack (t))
            if (e->message.isNoteOn())
            {
                ++notes;
                CHECK (e->message.getNoteNumber() >= 36);
                CHECK (e->message.getNoteNumber() < 52);
            }
    CHECK (notes == static_cast<int> (c1.cues.size()));
    file.deleteFile();

    ed->toggleFlip();
    auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    if (auto outPath = juce::SystemStats::getEnvironmentVariable ("SAMPLEX_SNAPSHOT", {}); outPath.isNotEmpty())
    {
        juce::File out (outPath.replace (".png", "-studio.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
    p.releaseResources();
}

TEST_CASE ("Note Repeat retriggers held notes on the grid; 16 Levels spreads a cue over the bank", "[plugin][perform]")
{
    juce::ScopedJuceInitialiser_GUI init;
    SampleXProcessor p;
    p.loadFile (writeDrumLoop ("perform_loop.wav"));
    REQUIRE (waitForAsset (p) != nullptr);
    const auto cue = p.addCueOnNote ({ 0, 4000 }, 36); // the kick at the start, short
    REQUIRE (cue.has_value());
    p.prepareToPlay (44100.0, 512);
    p.pollBackgroundWork();

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    // Note Repeat 1/16 at 120 BPM (no host): a hit every 5512.5 samples while the note is held.
    p.setRepeatFallbackBpm (120.0);
    p.setNoteRepeatRate (3);
    p.setNoteRepeat (true);
    std::vector<float> out;
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, 1.0f), 0);
    for (int b = 0; b < 60; ++b) // about 0.7 s
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        midi.clear();
        out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
    }
    midi.addEvent (juce::MidiMessage::noteOff (1, 36), 0);
    for (int b = 0; b < 20; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        midi.clear();
        out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
    }

    // Onsets: the level jumps from (near) silence; the cue is 4000 samples, shorter than a step.
    std::vector<size_t> onsets;
    for (size_t i = 64; i < out.size(); ++i)
        if (std::abs (out[i]) > 0.02f && (onsets.empty() || i - onsets.back() > 3000))
        {
            bool quietBefore = true;
            for (size_t j = i - 64; j < i - 8; ++j)
                quietBefore = quietBefore && std::abs (out[j]) < 0.002f;
            if (quietBefore || onsets.empty())
                onsets.push_back (i);
        }
    INFO ("onsets: " << onsets.size() << " at " << (onsets.size() > 5 ? juce::String ((int) onsets[0]) + " " + juce::String ((int) onsets[1]) + " " + juce::String ((int) onsets[2]) + " " + juce::String ((int) onsets[3]) + " " + juce::String ((int) onsets[4]) + " " + juce::String ((int) onsets[5]) : juce::String()));
    REQUIRE (onsets.size() >= 6);
    for (size_t k = 2; k < 6; ++k) // (the first onset is found late: the scan starts at 64)
    {
        const double gap = static_cast<double> (onsets[k] - onsets[k - 1]);
        CHECK (std::abs (gap - 5512.5) < 40.0); // sample-accurate up to the hit's own onset
    }
    const size_t heldUntil = 60 * 512;
    CHECK (onsets.back() < heldUntil + 600); // no new hits after the release
    p.setNoteRepeat (false);

    // 16 Levels (pitch): pad 8 plays the cue as it is, pad 16 eight semitones higher (shorter).
    p.setSixteenLevels (SampleXProcessor::SixteenLevels::pitch, *cue, 0);
    REQUIRE (p.getSixteenLevels() == SampleXProcessor::SixteenLevels::pitch);
    auto lengthOf = [&] (int note)
    {
        for (int b = 0; b < 20; ++b)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
        }
        midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        int last = 0;
        for (int b = 0; b < 30; ++b)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
            midi.clear();
            for (int i = 0; i < 512; ++i)
                if (std::abs (buffer.getSample (0, i)) > 1e-4f)
                    last = b * 512 + i;
        }
        midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        return last;
    };
    const int original = lengthOf (43);
    const int up = lengthOf (51);
    INFO ("original " << original << ", +8 st " << up);
    CHECK (std::abs (original - 4000) < 400);
    CHECK (std::abs (static_cast<double> (up) - 4000.0 / std::pow (2.0, 8.0 / 12.0)) < 400.0);
    CHECK (SampleXProcessor::sixteenLevelsLabel (SampleXProcessor::SixteenLevels::pitch, 15) == "+8 ST");

    p.setSixteenLevels (SampleXProcessor::SixteenLevels::off, {}, 0);
    CHECK (p.getSixteenLevels() == SampleXProcessor::SixteenLevels::off);
    p.releaseResources();
}

TEST_CASE ("Stems: the installed model splits a sample into four new sources, the original stays", "[plugin][stems]")
{
    juce::ScopedJuceInitialiser_GUI init;
    if (! SampleXProcessor::isStemModelInstalled())
    {
        WARN ("Stem model not installed (set SAMPLEX_STEMS_DIR): skipped");
        return;
    }
    SampleXProcessor p;
    const auto loop = writeDrumLoop ("stems_loop.wav");
    p.loadFile (loop);
    REQUIRE (waitForAsset (p) != nullptr);
    const auto original = p.getActiveSourceId();
    const auto sourcesBefore = p.getSources().slots().size();

    REQUIRE (p.startStemSplit());
    CHECK_FALSE (p.startStemSplit()); // one at a time
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 6000 && p.getStemStatus().running; ++i)
    {
        juce::Thread::sleep (20);
        p.pollBackgroundWork();
    }
    INFO (p.getStemStatus().message);
    REQUIRE_FALSE (p.getStemStatus().running);
    UNSCOPED_INFO ("split took " << (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0 << " s for 5 s of audio");
    REQUIRE (p.getLastStemFiles().size() == 4);
    CHECK (p.getSources().slots().size() == sourcesBefore + 4);
    CHECK (p.getActiveSourceId() == original);
    CHECK_FALSE (p.getStemStatus().failed);

    // Each stem lands whole on a free pad.
    const auto cuesBefore = p.getCues().size();
    for (int i = 0; i < 500 && p.getCues().size() < cuesBefore + 4; ++i)
    {
        juce::Thread::sleep (10);
        p.pollBackgroundWork();
    }
    REQUIRE (p.getCues().size() == cuesBefore + 4);
    std::vector<int> notes;
    for (const auto& c : p.getCues().cues())
        if (c.source != original)
        {
            notes.push_back (c.playback.midiNote);
            CHECK (c.range.start == 0);
        }
    CHECK (notes.size() == 4);
    CHECK (std::count_if (notes.begin(), notes.end(), [] (int n) { return n >= 36; }) == 4);
    CHECK (std::set<int> (notes.begin(), notes.end()).size() == 4);
    CHECK (p.getStemStatus().message.contains ("on pads"));

    // The stems add up to the mix below 16.5 kHz (Spleeter mutes above), and a drum loop lands in "drums".
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    auto read = [&] (const juce::File& f)
    {
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        juce::AudioBuffer<float> b (static_cast<int> (r->numChannels), static_cast<int> (r->lengthInSamples));
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        return b;
    };
    const auto mix = read (loop);
    std::vector<double> energy;
    juce::AudioBuffer<float> sum (mix.getNumChannels(), mix.getNumSamples());
    sum.clear();
    for (const auto& f : p.getLastStemFiles())
    {
        const auto s = read (f);
        CHECK (s.getNumSamples() == mix.getNumSamples());
        double e = 0.0;
        for (int c = 0; c < s.getNumChannels(); ++c)
        {
            sum.addFrom (c, 0, s, c, 0, s.getNumSamples());
            for (int i = 0; i < s.getNumSamples(); ++i)
                e += static_cast<double> (s.getSample (c, i)) * s.getSample (c, i);
        }
        energy.push_back (e);
    }
    double err = 0.0, ref = 0.0;
    for (int c = 0; c < mix.getNumChannels(); ++c)
        for (int i = 0; i < mix.getNumSamples(); ++i)
        {
            const double d = sum.getSample (c, i) - mix.getSample (c, i);
            err += d * d;
            ref += static_cast<double> (mix.getSample (c, i)) * mix.getSample (c, i);
        }
    const double residualDb = 10.0 * std::log10 (err / ref + 1e-20);
    INFO ("energy vocals " << energy[0] << ", drums " << energy[1] << ", bass " << energy[2] << ", other " << energy[3]
                           << "; residual " << residualDb << " dB");
    CHECK (residualDb < -12.0); // the test loop has noise hats up to 22 kHz; Spleeter mutes above 16.5 kHz
    CHECK (energy[1] > energy[0]);
    CHECK (energy[1] > energy[3]);
    for (const auto& f : p.getLastStemFiles())
        f.deleteFile();
}
