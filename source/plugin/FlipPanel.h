#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "samplex/core/Analysis.h"
#include "samplex/core/Flip.h"

namespace samplex
{

/** Flip Studio: Generate -> Preview -> Apply.

    Analyses the whole active source in the background (hits with kick/snare/hat classes,
    tempo, key, drum loop or not). GENERATE makes four concepts at once, each a different
    technique of the chosen vibe's recipe. Every concept can be previewed (an offline render of
    its pads, the pads themselves do not change), locked (kept on the next GENERATE), applied
    fully or only on the checked pads (one undo step), and exported as a MIDI pattern (click
    saves, drag into the DAW).

    Everything here is rule-based signal analysis, no trained model: it says "Flip", never
    "AI" (CLAUDE.md honesty rules). */
class FlipPanel final : public juce::Component, private juce::Timer
{
public:
    explicit FlipPanel (SampleXProcessor&);
    ~FlipPanel() override;

    /** Call regularly (editor timer): starts the analysis when the source changed or finished
        loading, and runs a pending Generate once the analysis is there. */
    void poll();

    /** Bank the flip goes to (the pad grid's current bank). */
    std::function<int()> getBank;
    /** "Auto-Chop": opens SmartCut for manual slicing. */
    std::function<void()> onOpenSmartCut;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int numConcepts = 4;

    // For tests ---------------------------------------------------------------------
    void analyseSynchronously();
    [[nodiscard]] const std::optional<core::SampleAnalysis>& getAnalysis() const noexcept { return analysis; }
    [[nodiscard]] bool isAnalysing() const noexcept { return analysing; }
    void setAlgorithm (core::FlipAlgorithm);
    void setVibe (core::FlipVibe);
    void setSeed (std::uint32_t s) noexcept { seed = s; }
    /** Makes the concepts (locked ones stay). Returns how many (0 while analysing). */
    int generate();
    /** Puts a concept on the pads of the current bank; checkedOnly: only its checked pads. */
    int applyConcept (int index, bool checkedOnly = false);
    void previewConcept (int index);
    void toggleLock (int index);
    void setPadChecked (int index, int pad, bool checked);
    [[nodiscard]] const std::vector<core::FlipResult>& getConcepts() const noexcept { return concepts; }
    [[nodiscard]] juce::File exportMidi (int index);
    [[nodiscard]] const juce::String& getSummary() const noexcept { return summary; }

private:
    struct MidiButton final : public juce::TextButton
    {
        MidiButton() : juce::TextButton ("MIDI") {}
        std::function<juce::File()> makeFile;
        void mouseDrag (const juce::MouseEvent&) override;
        bool dragged = false;
    };

    struct Row
    {
        juce::TextButton play { juce::String::fromUTF8 ("\xe2\x96\xb6") }, lock { "LOCK" }, apply { "APPLY" };
        MidiButton midi;
        juce::Rectangle<int> area;
    };

    void timerCallback() override;
    void startAnalysis();
    void analysisFinished (core::SampleAnalysis);
    [[nodiscard]] core::FlipSettings settings() const;
    [[nodiscard]] juce::String analysisText() const;
    [[nodiscard]] double stepSeconds() const;
    void scaleTempo (double factor);
    void select (int index);
    void updateRows();

    SampleXProcessor& processor;

    std::array<juce::TextButton, core::numFlipVibes> vibeButtons;
    juce::TextButton generateButton { "GENERATE 4 CONCEPTS" }, smartCutButton { "AUTO-CHOP..." },
                     inputButton { "SET INPUT" }, applyCheckedButton { "APPLY CHECKED" },
                     doubleTempo { "x2" }, halfTempo { "/2" };
    juce::ToggleButton preserveKey { "KEEP KEY" };
    juce::ComboBox techniqueBox;
    juce::Slider density { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox },
                 creativity { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::array<Row, numConcepts> rows;

    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName ("Flip analysis").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<std::uint64_t>> generation = std::make_shared<std::atomic<std::uint64_t>> (0);

    core::AudioAssetPtr analysedAsset;     // keeps the analysed audio alive and identifies it
    std::optional<core::SampleAnalysis> analysis;
    bool analysing = false, pendingGenerate = false;
    std::uint32_t seed = 1;
    core::FlipVibe vibe = core::FlipVibe::any;
    std::vector<core::FlipResult> concepts;
    std::array<bool, numConcepts> locked {};
    std::array<std::uint16_t, numConcepts> checked {};
    int selected = 0, playing = -1;
    juce::String summary;
    juce::Rectangle<int> titleArea, infoArea, techLabel, densityLabel, creativityLabel, maskArea, statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlipPanel)
};

} // namespace samplex
