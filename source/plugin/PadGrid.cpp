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
    gridArea = getLocalBounds().reduced (6);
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
    // The pad tray: a recessed light panel like the reference.
    const auto tray = getLocalBounds().toFloat();
    g.setColour (theme::chassisShade);
    g.fillRoundedRectangle (tray, 10.0f);
    g.setColour (theme::chassisEdge.withAlpha (0.8f));
    g.drawRoundedRectangle (tray.reduced (0.5f), 10.0f, 1.0f);
    static_assert (std::tuple_size_v<KeyMap> == 16);

    const auto selected = processor.getSelectedCue();
    const char bankLetter = static_cast<char> ('A' + bank);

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

        // 16 Levels: every pad of the bank plays the same cue at another level.
        juce::String levelLabel;
        if (const auto mode = processor.getSixteenLevels(); mode != SampleXProcessor::SixteenLevels::off && bank == processor.getSixteenLevelsBank())
            if (const auto* c = processor.getCues().find (processor.getSixteenLevelsCue()))
            {
                mapped = c;
                layers = 1;
                levelLabel = SampleXProcessor::sixteenLevelsLabel (mode, pad);
            }

        const bool pressed = pad == pressedPad;
        const bool isSelected = mapped != nullptr && mapped->id == selected;
        const float glowAmount = glow[static_cast<size_t> (pad)];
        const auto cueColour = mapped != nullptr ? juce::Colour (mapped->colourArgb) : theme::chassisEdge;

        // Drop shadow; pressed pads sit lower.
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRoundedRectangle (r.translated (0.0f, pressed ? 0.5f : 2.5f), 7.0f);
        if (pressed)
            r = r.translated (0.0f, 1.5f);

        // Soft glow in the cue colour around mapped pads (stronger on hits and selection).
        if (mapped != nullptr || pad == dropPad)
        {
            const auto halo = pad == dropPad ? theme::brandCopper : cueColour;
            const float a = pad == dropPad ? 0.9f : 0.28f + 0.5f * juce::jmax (glowAmount, isSelected ? 0.6f : 0.0f);
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (halo.withAlpha (a * 0.22f * static_cast<float> (4 - i)));
                g.drawRoundedRectangle (r.expanded (static_cast<float> (i)), 7.0f + static_cast<float> (i), 1.6f);
            }
        }

        // Body: cream with a soft vertical light; the selected pad glows amber like the reference.
        auto body = mapped != nullptr ? theme::padIvory : theme::padIvory.interpolatedWith (theme::chassisShade, 0.45f);
        if (isSelected)
            body = theme::padIvory.interpolatedWith (theme::ledAmber, 0.45f);
        g.setGradientFill (juce::ColourGradient (body.brighter (0.08f), r.getX(), r.getY(), body.darker (0.06f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 6.0f);

        if (glowAmount > 0.0f)
        {
            g.setColour (cueColour.withAlpha (0.35f * glowAmount));
            g.fillRoundedRectangle (r, 6.0f);
        }

        if (std::find (selectedNotes.begin(), selectedNotes.end(), note) != selectedNotes.end())
        {
            g.setColour (theme::brandCopper);
            g.drawRoundedRectangle (r.expanded (2.5f), 8.0f, 2.0f);
        }

        // Border: cue colour for mapped pads, a neutral edge for empty ones.
        g.setColour (mapped != nullptr ? cueColour.withAlpha (0.95f) : theme::chassisEdge.darker (0.1f));
        g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, mapped != nullptr ? 2.0f : 1.0f);

        // Activity strip in the cue colour at the top edge (brighter on hits), like a pad LED.
        if (mapped != nullptr)
        {
            g.setColour (cueColour.withAlpha (0.55f + 0.45f * glowAmount));
            g.fillRoundedRectangle (r.reduced (10.0f, 0.0f).withHeight (3.0f).translated (0.0f, 3.0f), 1.5f);
        }

        auto content = r.reduced (9.0f, 5.0f).withTrimmedTop (2.0f);
        auto top = content.removeFromTop (14.0f);

        g.setColour (theme::padText.withAlpha (0.7f));
        g.setFont (theme::label (12.5f, false));
        g.drawText (juce::String::charToString (bankLetter) + juce::String (pad + 1).paddedLeft ('0', 2), top, juce::Justification::centredLeft);

        // Computer key of the pad (or the prompt while assigning), top right.
        {
            const auto k = keys[static_cast<size_t> (pad)];
            const auto keyArea = top.removeFromRight (20.0f).withSizeKeepingCentre (20.0f, 15.0f);

            if (pad == assigningPad)
            {
                g.setColour (theme::brandCopper);
                g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
                g.setFont (theme::label (11.5f));
                g.drawText ("PRESS A KEY", content.removeFromBottom (16.0f), juce::Justification::centredRight);
            }
            else if (k != 0)
            {
                g.setColour (theme::padText.withAlpha (0.3f));
                g.drawRoundedRectangle (keyArea, 3.0f, 1.0f);
                g.setColour (theme::padText.withAlpha (0.65f));
                g.setFont (theme::value (10.5f));
                g.drawText (juce::String::charToString (k).toUpperCase(), keyArea, juce::Justification::centred);
            }
        }

        if (mapped != nullptr)
        {
            // Small colour chip with the cue number (number, not only colour, for colour-blind users).
            auto chip = top.removeFromRight (30.0f).withSizeKeepingCentre (28.0f, 13.0f).translated (-4.0f, 0.0f);
            g.setColour (cueColour);
            g.fillRoundedRectangle (chip, 2.5f);
            g.setColour (juce::Colour (0xff1d1b18));
            g.setFont (theme::label (10.5f));
            g.drawText (juce::String (mapped->id.value).paddedLeft ('0', 2), chip, juce::Justification::centred);

            g.setColour (theme::padText);
            g.setFont (theme::label (14.5f));
            auto name = mapped->name.empty() ? "CUE " + juce::String (mapped->id.value) : juce::String (mapped->name).toUpperCase();
            if (levelLabel.isNotEmpty())
                name = levelLabel;
            g.drawText (name + (layers > 1 ? "  +" + juce::String (layers - 1) : juce::String()),
                        content.removeFromBottom (17.0f), juce::Justification::bottomLeft, true);
        }
        else
        {
            g.setColour (theme::padText.withAlpha (0.4f));
            g.setFont (theme::label (13.0f, false));
            g.drawText (CuePanel::noteName (note), content.removeFromBottom (16.0f), juce::Justification::bottomLeft, true);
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
    dragStarted = false;

    if (pressedPad < 0)
        return;

    pressedNote = noteForPad (bank, pressedPad);

    if (e.mods.isShiftDown())
    {
        // Multi-selection for batch edits; does not play.
        const auto it = std::find (selectedNotes.begin(), selectedNotes.end(), pressedNote);
        if (it != selectedNotes.end())
            selectedNotes.erase (it);
        else
            selectedNotes.push_back (pressedNote);
        pressedPad = -1;
        pressedNote = -1;
        repaint (gridArea);
        if (onSelectionChanged)
            onSelectionChanged();
        return;
    }
    if (! selectedNotes.empty())
    {
        selectedNotes.clear();
        if (onSelectionChanged)
            onSelectionChanged();
    }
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

void PadGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (pressedPad < 0 || dragStarted || e.getDistanceFromDragStart() < 10 || padAt (e.getPosition()) == pressedPad)
        return;

    // Dragging a pad onto another one: stop the sound, then drag.
    dragStarted = true;
    processor.padReleased (pressedNote);
    const int note = pressedNote;
    pressedPad = -1;
    pressedNote = -1;
    repaint (gridArea);

    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        juce::Image image (juce::Image::ARGB, 70, 22, true);
        {
            juce::Graphics g (image);
            g.setColour (theme::brandCopper.withAlpha (0.9f));
            g.fillRoundedRectangle (image.getBounds().toFloat(), 4.0f);
            g.setColour (juce::Colours::white);
            g.setFont (theme::label (12.0f));
            g.drawText ("PAD", image.getBounds(), juce::Justification::centred);
        }
        container->startDragging ("pad:" + juce::String (note), this, juce::ScaledImage (image));
    }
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
    return s.startsWith ("sel:") || s.startsWith ("cue:") || s.startsWith ("pad:");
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

    if (s.startsWith ("pad:"))
    {
        const int from = s.fromFirstOccurrenceOf ("pad:", false, false).getIntValue();
        if (juce::ModifierKeys::currentModifiers.isAltDown())
            processor.duplicatePad (from, note);
        else
            processor.swapPads (from, note);
        return;
    }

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


namespace samplex
{

bool PadGrid::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (processor.getLoader().isSupportedFile (juce::File (f)))
            return true;
    return false;
}

void PadGrid::fileDragMove (const juce::StringArray&, int x, int y)
{
    const auto pad = padAt ({ x, y });
    if (pad != dropPad)
    {
        dropPad = pad;
        repaint (gridArea);
    }
}

void PadGrid::fileDragExit (const juce::StringArray&)
{
    dropPad = -1;
    repaint (gridArea);
}

void PadGrid::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto pad = padAt ({ x, y });
    dropPad = -1;
    repaint (gridArea);

    // One file per pad, from the pad dropped on upwards (more files fill the next pads).
    int next = pad < 0 ? 0 : pad;
    for (const auto& f : files)
    {
        const juce::File file (f);
        if (! processor.getLoader().isSupportedFile (file) || next > 15)
            continue;
        processor.loadFileToPad (file, noteForPad (bank, next++));
    }
}

} // namespace samplex
