#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "samplex/core/Analysis.h"
#include "samplex/core/Flip.h"

namespace samplex
{

/** "Sample Flip" box (Phase 12, first stage). Analyses the whole active source in the
    background (hits with kick/snare/hat classes, tempo, key, drum loop or not) and puts a
    flip on the pads of the current bank with one click, as one undo step.

    Everything here is rule-based signal analysis, no trained model: the box says "Flip",
    never "AI" (CLAUDE.md honesty rules). */
class FlipPanel final : public juce::Component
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

    // For tests ---------------------------------------------------------------------
    void analyseSynchronously();
    [[nodiscard]] const std::optional<core::SampleAnalysis>& getAnalysis() const noexcept { return analysis; }
    [[nodiscard]] bool isAnalysing() const noexcept { return analysing; }
    void setAlgorithm (core::FlipAlgorithm);
    void setSeed (std::uint32_t s) noexcept { seed = s; }
    int generate(); // returns the number of pads made (0 if waiting for the analysis)
    [[nodiscard]] const juce::String& getSummary() const noexcept { return summary; }

private:
    void startAnalysis();
    void analysisFinished (core::SampleAnalysis);
    [[nodiscard]] core::FlipSettings settings() const;
    [[nodiscard]] juce::String analysisText() const;
    void scaleTempo (double factor);

    SampleXProcessor& processor;

    juce::TextButton generateButton { "GENERATE FLIP" }, smartCutButton { "Auto-Chop..." },
                     doubleTempo { "x2" }, halfTempo { "/2" };
    juce::OwnedArray<juce::ToggleButton> algoButtons;
    juce::Slider density { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox },
                 variation { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName ("Flip analysis").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<std::uint64_t>> generation = std::make_shared<std::atomic<std::uint64_t>> (0);

    core::AudioAssetPtr analysedAsset;     // keeps the analysed audio alive and identifies it
    std::optional<core::SampleAnalysis> analysis;
    bool analysing = false, pendingGenerate = false;
    std::uint32_t seed = 1;
    juce::String summary;
    juce::Rectangle<int> titleArea, infoArea, densityLabel, variationLabel, algoLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlipPanel)
};

} // namespace samplex
