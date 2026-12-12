#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace samplex
{

class WaveformView;

/** SmartCut controls (Phase 9). Shown in place of the cue parameter strip while SmartCut is
    open. Every change re-analyses (debounced) and shows the cuts as a preview in the waveform;
    nothing changes until "Create cues". Works on the waveform selection, or on the whole
    source when nothing is selected. */
class SmartCutPanel final : public juce::Component,
                            private juce::Timer
{
public:
    SmartCutPanel (SampleXProcessor&, WaveformView&);
    ~SmartCutPanel() override;

    /** Opens: analyses and shows the preview. */
    void open();
    /** Closes: clears the preview. */
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return opened; }

    /** Call regularly (editor timer): re-analyses when the selection or source changed. */
    void poll();

    std::function<void()> onClosed;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** For tests. */
    [[nodiscard]] const std::vector<core::SamplePosition>& getCuts() const noexcept { return cuts; }
    void setRequest (const SampleXProcessor::SmartCutRequest&);
    void applyNow() { apply(); }

private:
    void timerCallback() override;
    void scheduleAnalysis();
    void analyse();
    void apply();
    void updateVisibility();
    [[nodiscard]] SampleXProcessor::SmartCutRequest currentRequest() const;

    SampleXProcessor& processor;
    WaveformView& waveform;
    bool opened = false;

    juce::ComboBox modeBox, beatsBox;
    juce::Slider sensitivity { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                 slices { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::TextButton applyButton { "Create cues" }, cancelButton { "Cancel" };

    void showResult();

    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("SmartCut").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<std::uint64_t>> generation = std::make_shared<std::atomic<std::uint64_t>> (0);
    bool analysing = false;
    SampleXProcessor::SmartCutMode shownMode = SampleXProcessor::SmartCutMode::transients;
    bool shownRangeIsSelection = false;
    std::vector<core::SamplePosition> cuts;
    core::SourceRange range;
    std::optional<core::SourceRange> lastSelection;
    std::uint64_t lastSource = 0;
    bool lastComplete = false;
    juce::String resultText;
    juce::Rectangle<int> titleArea, sensLabel, slicesLabel, modeLabel, beatsLabel, resultArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SmartCutPanel)
};

} // namespace samplex
