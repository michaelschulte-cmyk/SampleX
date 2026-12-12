#include "PadGrid.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

PadGrid::PadGrid (SampleXProcessor& p) : processor (p)
{
    const char* names[] = { "A", "B", "C", "D" };

    for (int b = 0; b < 4; ++b)
    {
        auto& button = bankButtons[b];
        button.setButtonText (names[b]);
        button.setClickingTogglesState (false);
        button.setWantsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonColourId, theme::panelGraphite);
        button.setColour (juce::TextButton::buttonOnColourId, theme::brandCopper);
        button.setColour (juce::TextButton::textColourOffId, theme::textOnDark);
        button.setColour (juce::TextButton::textColourOnId, theme::textOnDark);
        button.onClick = [this, b] { setBank (b); };
        addAndMakeVisible (button);
    }

    setBank (0);
}

void PadGrid::setBank (int newBank)
{
    bank = juce::jlimit (0, 3, newBank);

    for (int b = 0; b < 4; ++b)
        bankButtons[b].setToggleState (b == bank, juce::dontSendNotification);

    repaint();
}

void PadGrid::refresh() { repaint(); }

void PadGrid::updateLights()
{
    const auto now = juce::Time::getMillisecondCounter();
    bool changed = false;

    for (int pad = 0; pad < 16; ++pad)
    {
        const auto t = processor.getLastNoteOnTime (noteForPad (bank, pad));
        const auto age = t == 0 ? 10'000u : now - t;
        const float g = age < 250 ? 1.0f - static_cast<float> (age) / 250.0f : 0.0f;

        if (std::abs (g - glow[static_cast<size_t> (pad)]) > 0.01f)
        {
            glow[static_cast<size_t> (pad)] = g;
            changed = true;
        }
    }

    if (changed)
        repaint (gridArea);
}

void PadGrid::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (24);
    const int w = top.getWidth() / 4;

    for (auto& b : bankButtons)
        b.setBounds (top.removeFromLeft (w).reduced (2, 0));

    area.removeFromTop (6);
    const int side = juce::jmin (area.getWidth(), area.getHeight());
    gridArea = area.withSizeKeepingCentre (side, side);
}

juce::Rectangle<int> PadGrid::padBounds (int pad) const
{
    const int col = pad % 4;
    const int row = 3 - pad / 4; // pad 1 bottom left
    const int cell = gridArea.getWidth() / 4;
    return juce::Rectangle<int> (gridArea.getX() + col * cell, gridArea.getY() + row * cell, cell, cell).reduced (3);
}

int PadGrid::padAt (juce::Point<int> p) const
{
    for (int pad = 0; pad < 16; ++pad)
        if (padBounds (pad).contains (p))
            return pad;

    return -1;
}

void PadGrid::paint (juce::Graphics& g)
{
    const auto selected = processor.getSelectedCue();

    for (int pad = 0; pad < 16; ++pad)
    {
        const auto r = padBounds (pad).toFloat();
        const int note = noteForPad (bank, pad);
        const core::Cue* mapped = nullptr;
        int layers = 0;

        for (const auto& c : processor.getCues().cues())
            if (c.playback.midiNote == note)
            {
                if (mapped == nullptr || c.id == selected)
                    mapped = &c;
                ++layers;
            }

        g.setColour (theme::panelGraphite);
        g.fillRoundedRectangle (r, 5.0f);

        if (mapped != nullptr)
        {
            g.setColour (juce::Colour (mapped->colourArgb).withAlpha (0.85f));
            g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() - 6.0f), 3.0f);
        }

        if (const auto glowAmount = glow[static_cast<size_t> (pad)]; glowAmount > 0.0f)
        {
            g.setColour (theme::ledAmber.withAlpha (0.55f * glowAmount));
            g.fillRoundedRectangle (r, 5.0f);
        }

        if (pad == dropPad || pad == pressedPad)
        {
            g.setColour (theme::brandCopper);
            g.drawRoundedRectangle (r.reduced (1.0f), 5.0f, 2.0f);
        }
        else if (mapped != nullptr && mapped->id == selected)
        {
            g.setColour (theme::ledAmber);
            g.drawRoundedRectangle (r.reduced (1.0f), 5.0f, 1.5f);
        }

        auto text = r.reduced (6.0f, 4.0f);
        g.setColour (theme::textOnDark.withAlpha (0.6f));
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String::charToString (static_cast<juce::juce_wchar> ('A' + bank)) + juce::String (pad + 1).paddedLeft ('0', 2),
                    text.removeFromTop (12.0f), juce::Justification::topLeft);

        g.setColour (theme::textOnDark);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));

        if (mapped != nullptr)
            g.drawText ("Cue " + juce::String (mapped->id.value) + (layers > 1 ? " +" + juce::String (layers - 1) : juce::String()),
                        text, juce::Justification::centred);
    }
}

void PadGrid::mouseDown (const juce::MouseEvent& e)
{
    pressedPad = padAt (e.getPosition());

    if (pressedPad < 0)
        return;

    pressedNote = noteForPad (bank, pressedPad);
    const auto r = padBounds (pressedPad);
    const float velocity = 0.35f + 0.65f * (1.0f - static_cast<float> (e.y - r.getY()) / static_cast<float> (juce::jmax (1, r.getHeight())));
    processor.padPressed (pressedNote, velocity);

    for (const auto& c : processor.getCues().cues())
        if (c.playback.midiNote == pressedNote)
        {
            processor.selectCue (c.id);
            break;
        }

    repaint (gridArea);
}

void PadGrid::mouseUp (const juce::MouseEvent&)
{
    if (pressedNote >= 0)
        processor.padReleased (pressedNote);

    pressedPad = -1;
    pressedNote = -1;
    repaint (gridArea);
}

bool PadGrid::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("sel:") || s.startsWith ("cue:");
}

void PadGrid::itemDragEnter (const SourceDetails& d) { itemDragMove (d); }

void PadGrid::itemDragMove (const SourceDetails& d)
{
    const auto pad = padAt (d.localPosition.toInt());

    if (pad != dropPad)
    {
        dropPad = pad;
        repaint (gridArea);
    }
}

void PadGrid::itemDragExit (const SourceDetails&)
{
    dropPad = -1;
    repaint (gridArea);
}

void PadGrid::itemDropped (const SourceDetails& d)
{
    const auto pad = padAt (d.localPosition.toInt());
    dropPad = -1;
    repaint (gridArea);

    if (pad < 0)
        return;

    const int note = noteForPad (bank, pad);
    const auto s = d.description.toString();

    if (s.startsWith ("sel:"))
    {
        // "sel:<start>:<end>" in source frames of the active source.
        const auto parts = juce::StringArray::fromTokens (s.fromFirstOccurrenceOf ("sel:", false, false), ":", {});

        if (parts.size() == 2)
            processor.addCueOnNote ({ parts[0].getLargeIntValue(), parts[1].getLargeIntValue() }, note);
    }
    else if (s.startsWith ("cue:"))
    {
        const auto id = static_cast<std::uint64_t> (s.fromFirstOccurrenceOf ("cue:", false, false).getLargeIntValue());
        processor.assignNote (core::CueId { id }, note);
    }
}

} // namespace samplex
