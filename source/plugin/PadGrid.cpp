#include "PadGrid.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include "CuePanel.h"

namespace samplex
{

PadGrid::PadGrid (SampleXProcessor& p) : processor (p)
{
    keyHeldNote.fill (-1);
}

void PadGrid::setBank (int newBank)
{
    bank = juce::jlimit (0, 3, newBank);
    repaint();

    if (onBankChanged)
        onBankChanged (bank);
}

void PadGrid::refresh() { repaint(); }

PadGrid::KeyMap PadGrid::defaultKeys() noexcept
{
    // Same shape as the pads: bottom row = pads 1-4.
    return { 'z', 'x', 'c', 'v', 'a', 's', 'd', 'f', 'q', 'w', 'e', 'r', '1', '2', '3', '4' };
}

juce::String PadGrid::keysToString (const KeyMap& map)
{
    juce::StringArray parts;
    for (const auto k : map)
        parts.add (juce::String (static_cast<int> (k)));
    return parts.joinIntoString (",");
}

PadGrid::KeyMap PadGrid::keysFromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, ",", {});
    if (parts.size() != 16)
        return defaultKeys();

    KeyMap map {};
    for (int i = 0; i < 16; ++i)
    {
        const auto v = parts[i].getIntValue();
        map[static_cast<size_t> (i)] = v > 32 && v < 0x10000 ? static_cast<juce::juce_wchar> (v) : 0;
    }
    return map;
}

void PadGrid::setKeys (const KeyMap& map)
{
    keys = map;
    repaint();
}

namespace
{
    juce::juce_wchar keyCharOf (const juce::KeyPress& key)
    {
        auto c = key.getTextCharacter();
        if (c <= 32)
            c = static_cast<juce::juce_wchar> (key.getKeyCode());
        if (c <= 32 || c >= 0x10000)
            return 0;
        return juce::CharacterFunctions::toLowerCase (c);
    }

    bool isCharDown (juce::juce_wchar c)
    {
        return juce::KeyPress::isKeyCurrentlyDown (static_cast<int> (c))
            || juce::KeyPress::isKeyCurrentlyDown (static_cast<int> (juce::CharacterFunctions::toUpperCase (c)));
    }
}

void PadGrid::beginKeyAssignment (int pad)
{
    assigningPad = pad;
    repaint();
}

bool PadGrid::handleKeyPress (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (assigningPad >= 0)
    {
        if (key == juce::KeyPress::escapeKey)
        {
            assigningPad = -1;
            repaint();
            return true;
        }

        if (const auto c = keyCharOf (key); c != 0 && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            for (auto& k : keys)
                if (k == c)
                    k = 0; // one key plays one pad
            keys[static_cast<size_t> (assigningPad)] = c;
            assigningPad = -1;
            repaint();
            if (onKeysChanged)
                onKeysChanged();
        }
        return true; // swallow everything while assigning
    }

    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;

    const auto c = keyCharOf (key);
    if (c == 0)
        return false;

    for (int pad = 0; pad < 16; ++pad)
        if (keys[static_cast<size_t> (pad)] == c)
        {
            auto& held = keyHeldNote[static_cast<size_t> (pad)];
            if (held >= 0)
                return true; // auto-repeat while held

            held = noteForPad (bank, pad);
            processor.padPressed (held, 0.85f);
            glow[static_cast<size_t> (pad)] = 1.0f;

            for (const auto& cue : processor.getCues().cues())
                if (cue.playback.midiNote == held)
                {
                    processor.selectCue (cue.id);
                    break;
                }

            repaint (gridArea);
            return true;
        }

    return false;
}

void PadGrid::releaseLiftedKeys()
{
    for (int pad = 0; pad < 16; ++pad)
    {
        auto& held = keyHeldNote[static_cast<size_t> (pad)];
        if (held >= 0 && ! isCharDown (keys[static_cast<size_t> (pad)]))
        {
            processor.padReleased (held);
            held = -1;
        }
    }
}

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
    gridArea = getLocalBounds().reduced (10);
}

juce::Rectangle<int> PadGrid::padBounds (int pad) const
{
    const int col = pad % 4;
    const int row = 3 - pad / 4; // pad 1 bottom left
    const float cw = static_cast<float> (gridArea.getWidth()) / 4.0f;
    const float ch = static_cast<float> (gridArea.getHeight()) / 4.0f;
    return juce::Rectangle<float> (static_cast<float> (gridArea.getX()) + col * cw, static_cast<float> (gridArea.getY()) + row * ch, cw, ch)
               .reduced (5.0f, 4.0f).toNearestInt();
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
    // The pad well.
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    static_assert (std::tuple_size_v<KeyMap> == 16);

    const auto selected = processor.getSelectedCue();

    for (int pad = 0; pad < 16; ++pad)
    {
        auto r = padBounds (pad).toFloat();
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

        const bool pressed = pad == pressedPad;
        const float glowAmount = glow[static_cast<size_t> (pad)];

        // Selection / drop / hit halo (restrained, like the reference's active pad).
        if (pad == dropPad || glowAmount > 0.0f || (mapped != nullptr && mapped->id == selected))
        {
            const auto halo = pad == dropPad ? theme::brandCopper : theme::ledAmber;
            const float a = pad == dropPad ? 1.0f : juce::jmax (glowAmount, mapped != nullptr && mapped->id == selected ? 0.55f : 0.0f);
            g.setColour (halo.withAlpha (0.9f * a));
            g.drawRoundedRectangle (r.expanded (2.0f), 6.0f, 2.0f);
        }

        // Pad body: ivory, soft vertical light, shadow; pressed pads sit lower.
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (r.translated (0.0f, pressed ? 0.5f : 2.0f), 5.0f);

        if (pressed)
            r = r.translated (0.0f, 1.5f);

        const auto body = mapped != nullptr ? theme::padIvory : theme::padIvory.interpolatedWith (theme::panelWell, 0.35f);
        g.setGradientFill (juce::ColourGradient (body.brighter (0.06f), r.getX(), r.getY(), body.darker (0.08f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 5.0f);

        if (glowAmount > 0.0f)
        {
            g.setColour (theme::ledAmber.withAlpha (0.35f * glowAmount));
            g.fillRoundedRectangle (r, 5.0f);
        }

        auto content = r.reduced (8.0f, 5.0f);
        auto top = content.removeFromTop (14.0f);

        g.setColour (theme::padText.withAlpha (0.75f));
        g.setFont (theme::label (12.0f, false));
        g.drawText ("PAD " + juce::String (pad + 1).paddedLeft ('0', 2) + ":", top, juce::Justification::centredLeft);

        // Computer key of the pad (or the prompt while assigning), bottom right.
        {
            const auto k = keys[static_cast<size_t> (pad)];
            const auto keyArea = juce::Rectangle<float> (r.getRight() - 8.0f - 30.0f - 28.0f, r.getY() + 5.0f, 22.0f, 14.0f);

            if (pad == assigningPad)
            {
                g.setColour (theme::brandCopper);
                g.drawRoundedRectangle (r.reduced (1.0f), 5.0f, 2.0f);
                g.setFont (theme::label (11.5f));
                g.drawText ("PRESS A KEY", r.reduced (8.0f, 5.0f).removeFromBottom (16.0f), juce::Justification::centredRight);
            }
            else if (k != 0)
            {
                g.setColour (theme::padText.withAlpha (0.35f));
                g.drawRoundedRectangle (keyArea, 3.0f, 1.0f);
                g.setColour (theme::padText.withAlpha (0.7f));
                g.setFont (theme::value (11.0f));
                g.drawText (juce::String::charToString (k).toUpperCase(), keyArea, juce::Justification::centred);
            }
        }

        if (mapped != nullptr)
        {
            // Cue tag in the cue colour (number, not only colour, for colour-blind users).
            const auto colour = juce::Colour (mapped->colourArgb);
            auto tag = top.removeFromRight (30.0f);
            g.setColour (colour);
            g.fillRoundedRectangle (tag, 2.5f);
            g.setColour (theme::displayLcd);
            g.setFont (theme::label (11.5f));
            g.drawText ("C" + juce::String (mapped->id.value).paddedLeft ('0', 2), tag, juce::Justification::centred);

            g.setColour (theme::padText);
            g.setFont (theme::label (15.0f));
            const auto name = mapped->name.empty() ? "CUE " + juce::String (mapped->id.value) : juce::String (mapped->name).toUpperCase();
            g.drawText (name + (layers > 1 ? "  +" + juce::String (layers - 1) : juce::String()),
                        content.removeFromTop (18.0f), juce::Justification::centredLeft, true);

            // Colour bar.
            auto bar = content.removeFromBottom (5.0f);
            g.setColour (theme::padText.withAlpha (0.15f));
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (colour);
            g.fillRoundedRectangle (bar, 2.0f);
        }
        else
        {
            g.setColour (theme::padText.withAlpha (0.45f));
            g.setFont (theme::label (13.0f, false));
            g.drawText (CuePanel::noteName (note), content, juce::Justification::centredLeft, true);
        }
    }
}

void PadGrid::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        const int pad = padAt (e.getPosition());
        if (pad < 0)
            return;

        const auto current = keys[static_cast<size_t> (pad)];
        juce::PopupMenu menu;
        menu.addSectionHeader ("Pad " + juce::String (pad + 1));
        menu.addItem (1, "Assign computer key..." + (current != 0 ? "  (now: " + juce::String::charToString (current).toUpperCase() + ")" : juce::String()));
        menu.addItem (2, "Remove computer key", current != 0);
        menu.addSeparator();
        menu.addItem (3, "Reset all keys (1-4, Q-R, A-F, Z-V)");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safe = juce::Component::SafePointer<PadGrid> (this), pad] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == 1)
                safe->beginKeyAssignment (pad);
            else
            {
                if (result == 2)
                    safe->keys[static_cast<size_t> (pad)] = 0;
                else
                    safe->keys = defaultKeys();
                safe->repaint();
                if (safe->onKeysChanged)
                    safe->onKeysChanged();
            }
        });
        return;
    }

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
