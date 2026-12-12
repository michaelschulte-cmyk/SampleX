#include "VintageBar.h"

#include "LookAndFeel.h"
#include "Theme.h"

namespace samplex
{

namespace
{
    struct Model { core::HeritageModel model; const char* top; const char* bottom; };
    const Model models[] = {
        { core::HeritageModel::off,   "CLEAN", "(HD)" },
        { core::HeritageModel::h60,   "HERITAGE 60", "(12-bit)" },
        { core::HeritageModel::h1200, "HERITAGE 1200", "(12-bit)" },
        { core::HeritageModel::h950,  "HERITAGE 950", "(12-bit)" },
        { core::HeritageModel::h3000, "HERITAGE 3000", "(16-bit)" },
    };
}

void VintageBar::Segment::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const float alpha = isEnabled() ? 1.0f : 0.45f;

    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 5.0f, 5.0f, first, last, first, last);

    const auto base = on ? theme::ledAmber.interpolatedWith (theme::brandCopper, 0.35f) : theme::padIvory;
    g.setGradientFill (juce::ColourGradient (base.brighter (down ? 0.0f : 0.08f).withMultipliedAlpha (alpha), 0.0f, r.getY(),
                                             base.darker (on ? 0.12f : 0.1f).withMultipliedAlpha (alpha), 0.0f, r.getBottom(), false));
    g.fillPath (shape);

    if (highlighted && ! on)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillPath (shape);
    }

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.strokePath (shape, juce::PathStrokeType (1.0f));

    auto textArea = r.reduced (4.0f, 4.0f);
    g.setColour (theme::padText.withAlpha (alpha));
    g.setFont (theme::label (12.5f));
    g.drawText (line1, textArea.removeFromTop (textArea.getHeight() * 0.55f), juce::Justification::centredBottom);
    g.setColour (theme::padText.withAlpha (0.7f * alpha));
    g.setFont (theme::label (11.5f, false));
    g.drawText (line2, textArea, juce::Justification::centredTop);
}

VintageBar::VintageBar (SampleXProcessor& p) : processor (p)
{
    for (const auto& m : models)
    {
        auto seg = std::make_unique<Segment> (m.top, m.bottom);
        const auto info = core::heritage::info (m.model);
        seg->setTooltip (juce::String (info.name) + (juce::String (info.inspiredBy).isNotEmpty() ? juce::String (", ") + info.inspiredBy + " (not affiliated)" : juce::String())
                         + ". " + info.summary + ".");
        seg->setWantsKeyboardFocus (false);
        const auto model = m.model;
        seg->onClick = [this, model] { choose (model); };
        addAndMakeVisible (*seg);
        segments.push_back (std::move (seg));
    }
    segments.front()->first = true;
    segments.back()->last = true;

    dnaButton.setTooltip ("Machine DNA: rate, bits, converter curve, filters, drive and the 45 RPM trick.");
    dnaButton.setWantsKeyboardFocus (false);
    dnaButton.setClickingTogglesState (false);
    SampleXLookAndFeel::setDarkKey (dnaButton);
    dnaButton.onClick = [this] { if (onOpenDna) onOpenDna(); };
    addAndMakeVisible (dnaButton);
    refresh();
}

void VintageBar::setDnaOpen (bool open) { dnaButton.setToggleState (open, juce::dontSendNotification); }

void VintageBar::choose (core::HeritageModel model)
{
    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    if (cue == nullptr || cue->locked)
        return;

    auto pb = cue->playback;
    const float rec = pb.heritage.recordSemitones;
    pb.heritage = core::heritage::preset (model);
    pb.heritage.recordSemitones = model == core::HeritageModel::off ? 0.0f : rec;
    if (model == core::HeritageModel::off)
        pb.pitchSemitones += rec; // undo the 45 RPM compensation
    pb.sanitise();
    processor.setCuePlayback (cue->id, pb);
}

void VintageBar::refresh()
{
    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    const bool enabled = cue != nullptr && ! cue->locked;

    for (size_t i = 0; i < segments.size(); ++i)
    {
        const auto current = cue != nullptr ? cue->playback.heritage.model : core::HeritageModel::off;
        segments[i]->setToggleState (cue != nullptr && (current == models[i].model), juce::dontSendNotification);
        segments[i]->setEnabled (enabled);
    }
    dnaButton.setEnabled (enabled);
    repaint();
}

void VintageBar::paint (juce::Graphics& g)
{
    // Custom DNA: none of the model switches is lit, the DNA button says so.
    const auto* cue = processor.getCues().find (processor.getSelectedCue());
    if (cue != nullptr && cue->playback.heritage.model == core::HeritageModel::custom)
    {
        g.setColour (theme::ledAmber);
        g.drawRoundedRectangle (dnaButton.getBounds().toFloat().expanded (2.0f), 5.0f, 1.5f);
    }
}

void VintageBar::resized()
{
    auto r = getLocalBounds().reduced (0, 2);
    dnaButton.setBounds (r.removeFromRight (70).reduced (0, 6));
    r.removeFromRight (10);
    const int w = r.getWidth() / static_cast<int> (segments.size());
    for (auto& s : segments)
        s->setBounds (r.removeFromLeft (w));
}

} // namespace samplex
