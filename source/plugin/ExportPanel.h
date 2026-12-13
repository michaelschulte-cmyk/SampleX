#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "samplex/core/ExportPrep.h"

namespace samplex
{

class FlipPanel;

/** "Export for Suno": the beginner path from a flip to an audio file Suno can take
    (Create > Upload Audio). Two sources: a recording of what you play (REC), or the selected
    cue rendered as a loop. The export trims silence, keeps the length inside Suno's upload
    limits (repeats short takes up to 6 s, cuts long ones), normalises to -1 dBFS and writes a
    24-bit WAV to Music/SampleX Exports. The file can be dragged straight into a browser or DAW.

    Suno's limits come from its help pages (2026-12): uploads of 6 to 60 s, longer on paid
    plans; formats are not listed there, WAV is used as the common case. */
class ExportPanel final : public juce::Component,
                          private juce::Timer
{
public:
    ExportPanel (SampleXProcessor&, FlipPanel&);
    ~ExportPanel() override;

    void open();
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return opened; }
    std::function<void()> onClosed;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    // For tests ---------------------------------------------------------------------
    enum class Source { recording, cueLoop };
    void setSource (Source);
    /** Writes the file; returns it (or a non-existing file on failure, with the reason in getStatus()). */
    juce::File exportNow();
    [[nodiscard]] const juce::String& getStatus() const noexcept { return status; }
    [[nodiscard]] juce::File getLastExport() const { return lastExport; }

private:
    void timerCallback() override;
    void toggleRecording();
    void refresh();
    [[nodiscard]] juce::String fileNameFor (const juce::String& what) const;

    SampleXProcessor& processor;
    FlipPanel& flip;
    bool opened = false;

    juce::TextButton recButton { "REC" }, recordingSource { "RECORDING" }, cueSource { "SELECTED CUE AS LOOP" },
                     exportButton { "EXPORT WAV" }, showButton { "SHOW FILE" }, closeButton { "Close" };
    juce::ComboBox loopLength, maxLength;
    juce::ToggleButton trimButton { "Trim silence" }, normalizeButton { "Normalize -1 dB" };

    juce::String status;
    juce::File lastExport;
    juce::Rectangle<int> titleArea, textArea, recInfo, dragTile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};

} // namespace samplex
