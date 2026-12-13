#include "WaveformView.h"
#include "LookAndFeel.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

WaveformView::WaveformView (SampleXProcessor& p) : processor (p)
{
    zoomOutButton.setTooltip ("Zoom out (mouse wheel or pinch also zoom)");
    zoomInButton.setTooltip ("Zoom in (mouse wheel or pinch also zoom; Shift + wheel scrolls)");
    zoomFitButton.setTooltip ("Whole file (double-click the waveform)");
    zoomSelButton.setTooltip ("Zoom to the selection or the selected cue");
    zoomOutButton.onClick = [this] { zoomBy (0.5); };
    zoomInButton.onClick = [this] { zoomBy (2.0); };
    zoomFitButton.onClick = [this] { zoomToFit(); };
    zoomSelButton.onClick = [this] { zoomToSelection(); };

    for (auto* b : { &zoomOutButton, &zoomInButton, &zoomFitButton, &zoomSelButton })
    {
        b->setWantsKeyboardFocus (false);
        SampleXLookAndFeel::setDarkKey (*b);
        addAndMakeVisible (*b);
    }

    startTimerHz (30);
}

void WaveformView::zoomAround (core::SamplePosition anchor, double factor)
{
    if (sourceLength() <= 0 || factor <= 0.0)
        return;

    clampView();
    const double anchorFrac = static_cast<double> (anchor - viewStart) / static_cast<double> (juce::jmax<core::SamplePosition> (1, viewLength));
    viewLength = juce::jmax<core::SamplePosition> (1, static_cast<core::SamplePosition> (static_cast<double> (viewLength) / factor));
    viewStart = anchor - static_cast<core::SamplePosition> (anchorFrac * static_cast<double> (viewLength));
    clampView();
    repaint();
}

void WaveformView::zoomBy (double factor)
{
    clampView();
    zoomAround (viewStart + viewLength / 2, factor);
}

void WaveformView::zoomToFit()
{
    viewStart = 0;
    viewLength = 0;
    clampView();
    repaint();
}

void WaveformView::zoomToSelection()
{
    std::optional<core::SourceRange> r = selection;

    if (! r)
        if (const auto* c = processor.getCues().find (processor.getSelectedCue()); c != nullptr && c->source == processor.getActiveSourceId())
            r = c->range;

    if (! r || r->isEmpty())
        return;

    const auto margin = juce::jmax<core::SamplePosition> (16, r->length() / 20);
    viewStart = r->start - margin;
    viewLength = r->length() + 2 * margin;
    clampView();
    repaint();
}

void WaveformView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    if (mainArea.contains (e.getPosition()) || laneArea.contains (e.getPosition()))
        zoomAround (xToPosition (static_cast<float> (e.x)), static_cast<double> (scaleFactor));
}

void WaveformView::updateZoomButtons()
{
    zoomSelButton.setEnabled (selection.has_value() || processor.getCues().find (processor.getSelectedCue()) != nullptr);
}

void WaveformView::resized()
{
    auto b = getLocalBounds();
    overviewArea = b.removeFromBottom (28);
    b.removeFromBottom (6);
    laneArea = b.removeFromTop (laneHeight * maxLanes);
    b.removeFromTop (4);
    mainArea = b;

    // Zoom buttons at the top right, over the lanes.
    auto z = laneArea.withTrimmedRight (4).removeFromRight (4 * 38 + 3 * 3).withSizeKeepingCentre (4 * 38 + 3 * 3, 24).withY (laneArea.getY() + 2);
    for (auto* btn : { &zoomFitButton, &zoomSelButton, &zoomOutButton, &zoomInButton })
    {
        if (btn->getParentComponent() != this)
            continue; // moved into the editor's toolbar
        btn->setBounds (z.removeFromLeft (38));
        z.removeFromLeft (3);
    }
}

std::vector<int> WaveformView::assignLanes (const std::vector<const core::Cue*>& sorted)
{
    std::vector<int> lanes (sorted.size(), 0);
    std::vector<core::SamplePosition> laneEnd;

    for (size_t i = 0; i < sorted.size(); ++i)
    {
        int lane = -1;

        for (size_t l = 0; l < laneEnd.size(); ++l)
            if (laneEnd[l] <= sorted[i]->range.start)
            {
                lane = static_cast<int> (l);
                break;
            }

        if (lane < 0)
        {
            lane = static_cast<int> (laneEnd.size());
            laneEnd.push_back (0);
        }

        laneEnd[static_cast<size_t> (lane)] = sorted[i]->range.end;
        lanes[i] = lane;
    }

    return lanes;
}

void WaveformView::timerCallback()
{
    updateZoomButtons();
    const auto rev = processor.getRevision();
    bool playing = false;

    for (int i = 0; i < core::VoiceEngine::numSlots; ++i)
        playing = playing || processor.getVoices().getCursor (i).position >= 0.0;

    if (rev != lastRevision || playing)
    {
        lastRevision = rev;
        repaint();
    }
}

core::SamplePosition WaveformView::sourceLength() const
{
    const auto* slot = processor.getActiveSlot();
    return slot != nullptr && slot->asset != nullptr ? slot->asset->lengthInFrames() : 0;
}

void WaveformView::clampView()
{
    const auto len = sourceLength();

    if (len <= 0)
        return;

    const auto minLength = juce::jmax<core::SamplePosition> (8, mainArea.getWidth() / 16); // ~16 px per sample at max zoom

    if (viewLength <= 0 || viewLength > len)
        viewLength = len;

    viewLength = juce::jlimit<core::SamplePosition> (juce::jmin (minLength, len), len, viewLength);
    viewStart = juce::jlimit<core::SamplePosition> (0, len - viewLength, viewStart);
}

core::SamplePosition WaveformView::xToPosition (float x) const
{
    const auto frac = (x - static_cast<float> (mainArea.getX())) / static_cast<float> (juce::jmax (1, mainArea.getWidth()));
    return viewStart + static_cast<core::SamplePosition> (static_cast<double> (frac) * static_cast<double> (viewLength));
}

float WaveformView::positionToX (double pos) const
{
    return static_cast<float> (mainArea.getX())
         + static_cast<float> ((pos - static_cast<double> (viewStart)) / static_cast<double> (juce::jmax<core::SamplePosition> (1, viewLength)))
               * static_cast<float> (mainArea.getWidth());
}

void WaveformView::paint (juce::Graphics& g)
{
    g.setColour (theme::displayLcd);
    g.fillRoundedRectangle (mainArea.toFloat(), 6.0f);
    g.fillRoundedRectangle (overviewArea.toFloat(), 4.0f);
    g.setColour (theme::panelWell);
    g.fillRoundedRectangle (laneArea.toFloat(), 4.0f);

    const auto* slot = processor.getActiveSlot();
    cueBars.clear();

    if (slot == nullptr || slot->asset == nullptr || slot->peaks == nullptr)
    {
        g.setColour (theme::textOnDark);
        g.setFont (theme::label (18.0f, false));
        const auto msg = slot == nullptr ? juce::String ("Drop a sample anywhere in the window (or click LOAD)\n"
                                                         "then GENERATE FLIP, play the pads with Z X C V / A S D F / Q W E R / 1 2 3 4,\n"
                                                         "and EXPORT a WAV for Suno or your DAW. PLAY or the space bar plays the whole sample.")
                       : slot->message.isNotEmpty() ? slot->message
                                                    : juce::String ("Opening file...");
        g.drawFittedText (msg, mainArea.reduced (20), juce::Justification::centred, 3);
    }
    else
    {
        const auto& asset = *slot->asset;

        if (slot->ref.id.value != lastSource)
        {
            lastSource = slot->ref.id.value;
            viewStart = 0;
            viewLength = 0;
            selection.reset();
        }

        clampView();
        const core::SourceRange range { viewStart, viewStart + viewLength };

        // Cue regions tint the background and colour the waveform (as in the design reference).
        // Where cues overlap, the selected cue wins, otherwise the later start.
        columnColour.assign (static_cast<size_t> (mainArea.getWidth()), theme::textOnDark.withAlpha (0.85f));
        {
            std::vector<const core::Cue*> ordered;
            for (const auto& c : processor.getCues().cues())
                if (c.source == slot->ref.id)
                    ordered.push_back (&c);

            const auto selectedId = processor.getSelectedCue();
            std::stable_sort (ordered.begin(), ordered.end(), [selectedId] (const core::Cue* a, const core::Cue* b)
            {
                const bool sa = a->id == selectedId, sb = b->id == selectedId;
                return sa != sb ? sb : a->range.start < b->range.start;
            });

            for (const auto* c : ordered)
            {
                const auto x0 = juce::jmax (static_cast<float> (mainArea.getX()), positionToX (static_cast<double> (c->range.start)));
                const auto x1 = juce::jmin (static_cast<float> (mainArea.getRight()), positionToX (static_cast<double> (c->range.end)));

                if (x1 <= x0)
                    continue;

                const auto colour = juce::Colour (c->colourArgb);
                g.setGradientFill (juce::ColourGradient (colour.withAlpha (c->id == selectedId ? 0.42f : 0.30f), 0.0f, static_cast<float> (mainArea.getY()),
                                                         colour.withAlpha (c->id == selectedId ? 0.22f : 0.12f), 0.0f, static_cast<float> (mainArea.getBottom()), false));
                g.fillRect (x0, static_cast<float> (mainArea.getY()), x1 - x0, static_cast<float> (mainArea.getHeight()));

                const int c0 = juce::jlimit (0, mainArea.getWidth(), static_cast<int> (x0) - mainArea.getX());
                const int c1 = juce::jlimit (0, mainArea.getWidth(), static_cast<int> (std::ceil (x1)) - mainArea.getX());
                for (int x = c0; x < c1; ++x)
                    columnColour[static_cast<size_t> (x)] = colour.brighter (0.25f);
            }
        }

        if (selection)
        {
            const auto x0 = juce::jmax (static_cast<float> (mainArea.getX()), positionToX (static_cast<double> (selection->start)));
            const auto x1 = juce::jmin (static_cast<float> (mainArea.getRight()), positionToX (static_cast<double> (selection->end)));
            g.setColour (theme::ledAmber.withAlpha (0.16f));
            g.fillRect (x0, static_cast<float> (mainArea.getY()), juce::jmax (1.0f, x1 - x0), static_cast<float> (mainArea.getHeight()));
        }

        const int numCh = asset.numChannels();
        auto area = mainArea.reduced (0, 6);
        const int chHeight = area.getHeight() / juce::jmax (1, numCh);

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto lane = area.removeFromTop (chHeight);
            g.setColour (theme::textOnDark.withAlpha (0.08f));
            g.drawHorizontalLine (lane.getCentreY(), static_cast<float> (lane.getX()), static_cast<float> (lane.getRight()));
            drawChannel (g, lane, ch, range, theme::textOnDark.withAlpha (0.85f));
        }

        drawGrid (g);
        drawCues (g);

        // Hold. Press. Play.: show where the cue will go and what to do.
        if (createByHold && processor.isCreateArmed())
        {
            const auto r = selection && ! selection->isEmpty() ? *selection : holdRange (dragAnchor);
            const float x0 = positionToX (static_cast<double> (r.start)), x1 = positionToX (static_cast<double> (r.end));
            g.setColour (theme::ledAmber.withAlpha (0.18f));
            g.fillRect (juce::Rectangle<float> (x0, static_cast<float> (mainArea.getY()), juce::jmax (2.0f, x1 - x0), static_cast<float> (mainArea.getHeight())));
            g.setColour (theme::ledAmber);
            g.drawVerticalLine (juce::roundToInt (x0), static_cast<float> (mainArea.getY()), static_cast<float> (mainArea.getBottom()));
            g.setFont (theme::label (14.0f));
            const auto label = juce::Rectangle<float> (x0 + 6.0f, static_cast<float> (mainArea.getY()) + 6.0f, 230.0f, 22.0f);
            g.setColour (theme::panelWell.withAlpha (0.85f));
            g.fillRoundedRectangle (label, 4.0f);
            g.setColour (theme::ledAmber);
            g.drawText ("PRESS A KEY OR PAD TO MAP", label, juce::Justification::centred);
        }

        // SmartCut preview.
        if (cutPreviewRange)
        {
            const float top = static_cast<float> (mainArea.getY()), bottom = static_cast<float> (mainArea.getBottom());
            g.setColour (theme::ledAmber.withAlpha (0.9f));
            const float dash[] = { 5.0f, 3.0f };

            for (const auto pos : cutPreview)
            {
                if (pos < viewStart || pos >= viewStart + viewLength)
                    continue;
                const auto x = positionToX (static_cast<double> (pos));
                g.drawDashedLine ({ x, top, x, bottom }, dash, 2, 1.5f);
            }

            g.setColour (theme::ledAmber.withAlpha (0.5f));
            for (const auto edge : { cutPreviewRange->start, cutPreviewRange->end })
                if (edge >= viewStart && edge <= viewStart + viewLength)
                    g.drawVerticalLine (juce::roundToInt (positionToX (static_cast<double> (edge))), top, bottom);
        }

        // Playback cursors (one per sounding voice).
        g.setColour (theme::ledAmber);

        for (int i = 0; i < core::VoiceEngine::numSlots; ++i)
        {
            const auto voiceCursor = processor.getVoices().getCursor (i);

            if (voiceCursor.source != processor.getActiveSourceId().value)
                continue;

            const auto pos = voiceCursor.position;

            if (pos >= static_cast<double> (viewStart) && pos < static_cast<double> (viewStart + viewLength))
                g.drawVerticalLine (juce::roundToInt (positionToX (pos)), static_cast<float> (mainArea.getY()), static_cast<float> (mainArea.getBottom()));
        }

        drawOverview (g, overviewArea);

        g.setFont (theme::label (14.0f, false));

        if (! asset.isComplete())
        {
            const auto pct = 100.0 * static_cast<double> (asset.framesAvailable()) / static_cast<double> (asset.lengthInFrames());
            g.setColour (theme::textOnDark);
            g.drawText ("Loading " + juce::String (pct, 0) + " %", mainArea.reduced (10, 6), juce::Justification::topRight);
        }

        if (slot->message.isNotEmpty())
        {
            g.setColour (theme::cueRust);
            g.drawFittedText (slot->message, mainArea.reduced (10, 6), juce::Justification::bottomLeft, 2);
        }
    }

    if (dragHover)
    {
        g.setColour (theme::ledAmber.withAlpha (0.8f));
        g.drawRoundedRectangle (mainArea.toFloat().reduced (1.0f), 6.0f, 2.0f);
    }
}

void WaveformView::setCutPreview (std::vector<core::SamplePosition> cuts, std::optional<core::SourceRange> range)
{
    cutPreview = std::move (cuts);
    cutPreviewRange = range;
    repaint();
}

void WaveformView::drawCues (juce::Graphics& g)
{
    std::vector<const core::Cue*> visible;

    for (const auto& c : processor.getCues().cues())
        if (c.source == processor.getActiveSourceId())
            visible.push_back (&c);

    std::sort (visible.begin(), visible.end(), [] (const core::Cue* a, const core::Cue* b)
    {
        return a->range.start != b->range.start ? a->range.start < b->range.start : a->id.value < b->id.value;
    });

    const auto lanes = assignLanes (visible);
    g.setFont (theme::label (11.0f));

    for (size_t i = 0; i < visible.size(); ++i)
    {
        const auto& c = *visible[i];
        const int lane = juce::jmin (lanes[i], maxLanes - 1); // deeper overlaps share the last lane
        auto x0 = positionToX (static_cast<double> (c.range.start));
        auto x1 = positionToX (static_cast<double> (c.range.end));

        if (x1 < static_cast<float> (mainArea.getX()) || x0 > static_cast<float> (mainArea.getRight()))
            continue;

        x0 = juce::jmax (x0, static_cast<float> (mainArea.getX()));
        x1 = juce::jmin (x1, static_cast<float> (mainArea.getRight()));

        const juce::Rectangle<float> bar (x0, static_cast<float> (laneArea.getY() + lane * laneHeight + 1),
                                          juce::jmax (3.0f, x1 - x0), static_cast<float> (laneHeight - 2));
        const auto colour = juce::Colour (c.colourArgb);
        const bool selected = c.id == processor.getSelectedCue();

        g.setColour (colour.withAlpha (selected ? 1.0f : 0.8f));
        g.fillRoundedRectangle (bar, 3.0f);

        if (selected)
        {
            g.setColour (theme::ledAmber);
            g.drawRoundedRectangle (bar, 3.0f, 1.5f);
        }

        // Cue number (not only colour) keeps cues distinguishable for colour-blind users.
        const auto label = juce::String (c.id.value) + (c.locked ? " L" : "") + (c.name.empty() ? "" : "  " + juce::String (c.name));
        g.setColour (theme::displayLcd);
        g.drawText (label, bar.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);

        // Start marker through the waveform, with the cue's number at the top and a small
        // start triangle at the bottom (as in the design reference).
        const auto startX = positionToX (static_cast<double> (c.range.start));
        const auto top = static_cast<float> (mainArea.getY()), bottom = static_cast<float> (mainArea.getBottom());
        if (startX >= static_cast<float> (mainArea.getX()) && startX <= static_cast<float> (mainArea.getRight()))
        {
            g.setColour (colour.withAlpha (0.95f));
            g.fillRect (startX, top, 1.6f, bottom - top);
            juce::Path tri;
            tri.addTriangle (startX + 2.0f, bottom - 11.0f, startX + 2.0f, bottom - 3.0f, startX + 8.0f, bottom - 7.0f);
            g.fillPath (tri);
        }
        if (x1 - x0 > 20.0f)
        {
            g.setColour (colour.brighter (0.35f));
            g.setFont (theme::value (12.5f));
            g.drawText (juce::String (static_cast<int> (i) + 1).paddedLeft ('0', 2),
                        juce::Rectangle<float> (x0 + (selected ? 20.0f : 5.0f), top + 3.0f, juce::jmin (40.0f, x1 - x0 - 6.0f), 15.0f), juce::Justification::centredLeft, false);
            g.setFont (theme::label (11.0f));
        }

        cueBars.push_back ({ c.id, bar });
    }

    // S / E flags on the selected cue's edges (drag them to resize).
    if (const auto* sel = processor.getCues().find (processor.getSelectedCue()); sel != nullptr && sel->source == processor.getActiveSourceId())
    {
        const auto top = static_cast<float> (mainArea.getY());
        const auto colour = juce::Colour (sel->colourArgb);
        int index = 0;
        for (const auto& [x, text] : { std::pair<float, const char*> { positionToX (static_cast<double> (sel->range.start)), "S" },
                                       std::pair<float, const char*> { positionToX (static_cast<double> (sel->range.end)), "E" } })
        {
            if (x < static_cast<float> (mainArea.getX()) - 1.0f || x > static_cast<float> (mainArea.getRight()) + 1.0f)
            {
                ++index;
                continue;
            }
            g.setColour (theme::padIvory);
            g.fillRect (x - 0.75f, top, 1.5f, static_cast<float> (mainArea.getHeight()));
            const bool isEnd = index == 1;
            juce::Path flag;
            const float fx = isEnd ? x - 16.0f : x;
            flag.addRoundedRectangle (fx, top, 16.0f, 18.0f, 2.5f);
            flag.addTriangle (fx, top + 17.0f, fx + 16.0f, top + 17.0f, isEnd ? x : x, top + 24.0f);
            g.fillPath (flag);
            g.setColour (colour.darker (0.6f));
            g.setFont (theme::label (13.0f));
            g.drawText (text, juce::Rectangle<float> (fx, top + 1.0f, 16.0f, 16.0f), juce::Justification::centred);
            ++index;
        }
    }
}

void WaveformView::drawChannel (juce::Graphics& g, juce::Rectangle<int> lane, int channel, core::SourceRange range, juce::Colour colour)
{
    const auto* slot = processor.getActiveSlot();
    const auto& asset = *slot->asset;
    const auto& cache = *slot->peaks;
    const int width = lane.getWidth();
    const float mid = static_cast<float> (lane.getCentreY());
    const float half = static_cast<float> (lane.getHeight()) * 0.5f - 1.0f;

    if (range.length() <= width / 2)
    {
        // Sample level: draw the actual sample values as connected points.
        const float* data = asset.channel (channel);
        const auto end = juce::jmin (range.end, cache.framesCovered());
        juce::Path path;
        bool started = false;
        g.setColour (colour);

        for (auto i = range.start; i < end; ++i)
        {
            const float x = positionToX (static_cast<double> (i) + 0.5);
            const float y = mid - juce::jlimit (-1.0f, 1.0f, data[i]) * half;

            if (! started) { path.startNewSubPath (x, y); started = true; }
            else            path.lineTo (x, y);

            g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
        }

        g.setColour (colour.withAlpha (0.7f));
        g.strokePath (path, juce::PathStrokeType (1.2f));
        return;
    }

    cache.query (channel, range, width, scratch);
    g.setColour (colour);
    const bool tinted = columnColour.size() == static_cast<size_t> (width) && lane.getX() == mainArea.getX();
    juce::Colour last = colour;

    for (int x = 0; x < width; ++x)
    {
        if (tinted && columnColour[static_cast<size_t> (x)] != last)
        {
            last = columnColour[static_cast<size_t> (x)];
            g.setColour (last);
        }

        const auto& m = scratch[static_cast<size_t> (x)];
        const float top = mid - juce::jlimit (-1.0f, 1.0f, m.max) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 1.0f, m.min) * half;
        g.fillRect (static_cast<float> (lane.getX() + x), top, 1.0f, juce::jmax (1.0f, bottom - top));
    }
}

void WaveformView::drawOverview (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto* slot = processor.getActiveSlot();
    const auto len = slot->asset->lengthInFrames();
    slot->peaks->query (0, { 0, len }, area.getWidth(), scratch);

    const float mid = static_cast<float> (area.getCentreY());
    const float half = static_cast<float> (area.getHeight()) * 0.5f - 2.0f;
    g.setColour (theme::textOnDark.withAlpha (0.5f));

    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto& m = scratch[static_cast<size_t> (x)];
        const float top = mid - juce::jlimit (-1.0f, 1.0f, m.max) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 1.0f, m.min) * half;
        g.fillRect (static_cast<float> (area.getX() + x), top, 1.0f, juce::jmax (1.0f, bottom - top));
    }

    const auto x0 = static_cast<float> (area.getX()) + static_cast<float> (viewStart) / static_cast<float> (len) * static_cast<float> (area.getWidth());
    const auto w = juce::jmax (2.0f, static_cast<float> (viewLength) / static_cast<float> (len) * static_cast<float> (area.getWidth()));
    g.setColour (theme::ledAmber.withAlpha (0.25f));
    g.fillRect (x0, static_cast<float> (area.getY()), w, static_cast<float> (area.getHeight()));
    g.setColour (theme::ledAmber);
    g.drawRect (x0, static_cast<float> (area.getY()), w, static_cast<float> (area.getHeight()), 1.0f);
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (sourceLength() <= 0)
        return;

    clampView();

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        viewStart -= static_cast<core::SamplePosition> (static_cast<double> (delta) * static_cast<double> (viewLength) * 0.5);
    }
    else
    {
        const auto anchor = xToPosition (static_cast<float> (e.x));
        const double factor = std::pow (0.5, static_cast<double> (wheel.deltaY) * 2.0);
        const auto newLength = static_cast<core::SamplePosition> (static_cast<double> (viewLength) * factor);
        const double anchorFrac = static_cast<double> (anchor - viewStart) / static_cast<double> (juce::jmax<core::SamplePosition> (1, viewLength));
        viewLength = juce::jmax<core::SamplePosition> (1, newLength);
        viewStart = anchor - static_cast<core::SamplePosition> (anchorFrac * static_cast<double> (viewLength));
    }

    clampView();
    repaint();
}

std::optional<WaveformView::EdgeHit> WaveformView::edgeAt (juce::Point<float> p) const
{
    constexpr float tolerance = 6.0f;

    if (laneArea.contains (p.toInt()))
    {
        for (const auto& bar : cueBars)
            if (bar.bounds.expanded (tolerance, 0.0f).contains (p))
            {
                const auto* c = processor.getCues().find (bar.id);
                if (c == nullptr || c->locked || bar.bounds.getWidth() < 3.0f * tolerance)
                    continue;
                if (std::abs (p.x - bar.bounds.getX()) <= tolerance)
                    return EdgeHit { bar.id, true };
                if (std::abs (p.x - bar.bounds.getRight()) <= tolerance)
                    return EdgeHit { bar.id, false };
            }
        return std::nullopt;
    }

    if (mainArea.contains (p.toInt()))
        if (const auto* c = processor.getCues().find (processor.getSelectedCue());
            c != nullptr && ! c->locked && c->source == processor.getActiveSourceId())
        {
            if (std::abs (p.x - positionToX (static_cast<double> (c->range.start))) <= tolerance)
                return EdgeHit { c->id, true };
            if (std::abs (p.x - positionToX (static_cast<double> (c->range.end))) <= tolerance)
                return EdgeHit { c->id, false };
        }

    return std::nullopt;
}

void WaveformView::beginCueEdit (core::CueId id, DragMode mode, core::SamplePosition anchor)
{
    const auto* c = processor.getCues().find (id);
    if (c == nullptr || c->locked)
        return;

    if (learnByHold)
        processor.armLearn ({});
    learnByHold = false;

    editCue = id;
    editOriginal = c->range;
    dragAnchor = anchor;
    dragMode = mode;
    processor.selectCue (id);
    processor.beginCueEditGesture();
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    if (edgeAt (e.position))
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (laneArea.contains (e.getPosition()))
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragMode = DragMode::none;

    if (sourceLength() <= 0)
        return;

    dragStartView = viewStart;

    if (overviewArea.contains (e.getPosition()))
    {
        dragMode = DragMode::overview;
        mouseDrag (e);
        return;
    }

    if (! e.mods.isShiftDown())
        if (const auto edge = edgeAt (e.position))
        {
            const auto* c = processor.getCues().find (edge->id);
            beginCueEdit (edge->id, edge->start ? DragMode::cueStart : DragMode::cueEnd, edge->start ? c->range.start : c->range.end);
            return;
        }

    if (laneArea.contains (e.getPosition()))
    {
        for (const auto& bar : cueBars)
            if (bar.bounds.contains (e.position))
            {
                processor.selectCue (bar.id);
                pressedCue = bar.id;
                dragMode = DragMode::cueBar;

                // Method B: a key held on the controller + click on the cue maps that key.
                if (const auto note = processor.getHeldNote(); note >= 0)
                {
                    processor.assignNote (bar.id, note);
                    return;
                }

                // Method A: while the mouse is held, the next note pressed maps to this cue.
                if (! processor.getCues().find (bar.id)->locked)
                {
                    processor.armLearn (bar.id);
                    learnByHold = true;
                }

                return;
            }

        processor.selectCue ({});
        return;
    }

    if (mainArea.contains (e.getPosition()))
    {
        const auto pos = xToPosition (static_cast<float> (e.x));

        if (e.mods.isShiftDown() || e.mods.isMiddleButtonDown())
        {
            dragMode = DragMode::scroll;
        }
        else if (selection && pos >= selection->start && pos < selection->end && ! e.mods.isAltDown())
        {
            dragMode = DragMode::moveSelection; // drag it onto a pad; Alt-drag starts a new selection
        }
        else
        {
            dragMode = DragMode::select;
            dragAnchor = snapPosition (juce::jlimit<core::SamplePosition> (0, sourceLength(), xToPosition (static_cast<float> (e.x))));
            selection.reset();
            // Hold. Press. Play.: while held, the next key or pad makes a cue here.
            processor.armCreate (holdRange (dragAnchor));
            createByHold = processor.isCreateArmed();
            repaint();
        }
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    const auto len = sourceLength();

    if (len <= 0)
        return;

    switch (dragMode)
    {
        case DragMode::overview:
        {
            const auto frac = static_cast<double> (e.x - overviewArea.getX()) / static_cast<double> (juce::jmax (1, overviewArea.getWidth()));
            viewStart = static_cast<core::SamplePosition> (frac * static_cast<double> (len)) - viewLength / 2;
            break;
        }
        case DragMode::scroll:
        {
            const auto framesPerPixel = static_cast<double> (viewLength) / static_cast<double> (juce::jmax (1, mainArea.getWidth()));
            viewStart = dragStartView - static_cast<core::SamplePosition> (e.getDistanceFromDragStartX() * framesPerPixel);
            break;
        }
        case DragMode::select:
        {
            snapBypass = e.mods.isCommandDown();
            const auto pos = juce::jlimit<core::SamplePosition> (0, len, snapPosition (xToPosition (static_cast<float> (e.x))));
            selection = core::makeValidRange (dragAnchor, pos, len);
            if (createByHold && selection && ! selection->isEmpty())
                processor.armCreate (*selection); // hold a dragged range and press: that range becomes the cue
            break;
        }
        case DragMode::cueBar:
            // Sideways: move the cue. Downwards (towards the pads) or with Alt: drag onto a pad.
            if (e.getDistanceFromDragStart() > 4 && ! e.mods.isAltDown()
                && std::abs (e.getDistanceFromDragStartX()) >= std::abs (e.getDistanceFromDragStartY()))
            {
                const auto* c = processor.getCues().find (pressedCue);
                if (c != nullptr && ! c->locked)
                {
                    beginCueEdit (pressedCue, DragMode::cueMove, xToPosition (static_cast<float> (e.getMouseDownX())));
                    mouseDrag (e);
                    return;
                }
            }

            if (e.getDistanceFromDragStart() > 6)
            {
                if (learnByHold)
                    processor.armLearn ({});

                learnByHold = false;
                dragMode = DragMode::none;
                startDragToPad ("cue:" + juce::String (pressedCue.value), "Cue " + juce::String (pressedCue.value));
            }
            return;
        case DragMode::moveSelection:
            if (e.getDistanceFromDragStart() > 6 && selection)
            {
                dragMode = DragMode::none;
                startDragToPad ("sel:" + juce::String (selection->start) + ":" + juce::String (selection->end), "New cue");
            }
            return;
        case DragMode::cueStart:
        case DragMode::cueEnd:
        case DragMode::cueMove:
        {
            snapBypass = e.mods.isCommandDown();
            const auto raw = juce::jlimit<core::SamplePosition> (0, len, xToPosition (static_cast<float> (e.x)));
            const auto pos = dragMode == DragMode::cueMove ? raw : snapPosition (raw);
            auto r = editOriginal;

            if (dragMode == DragMode::cueStart)
                r.start = juce::jlimit<core::SamplePosition> (0, r.end - 1, pos);
            else if (dragMode == DragMode::cueEnd)
                r.end = juce::jlimit<core::SamplePosition> (r.start + 1, len, pos);
            else
            {
                // A move snaps its start.
                const auto wanted = editOriginal.start + (raw - dragAnchor);
                const auto start = juce::jlimit<core::SamplePosition> (0, len - editOriginal.length(), snapPosition (wanted));
                r = { start, start + editOriginal.length() };
            }

            processor.setCueRange (editCue, r);
            repaint();
            return;
        }
        case DragMode::none:
            return;
    }

    clampView();
    repaint();
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    snapBypass = false;
    if (createByHold && processor.isCreateArmed())
        processor.armCreate ({}); // released without pressing a key
    createByHold = false;
    if (dragMode == DragMode::cueStart || dragMode == DragMode::cueEnd || dragMode == DragMode::cueMove)
        processor.endCueEditGesture(); // one undo step for the whole drag

    if (learnByHold && processor.getLearnTarget() == pressedCue)
        processor.armLearn ({}); // released without pressing a key

    if (dragMode == DragMode::moveSelection)
        clearSelection(); // a click inside the selection without dragging clears it

    learnByHold = false;
    dragMode = DragMode::none;
}

void WaveformView::startDragToPad (const juce::String& description, const juce::String& label)
{
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this);

    if (container == nullptr)
        return;

    juce::Image image (juce::Image::ARGB, 110, 26, true);
    {
        juce::Graphics g (image);
        g.setColour (theme::brandCopper.withAlpha (0.9f));
        g.fillRoundedRectangle (image.getBounds().toFloat(), 4.0f);
        g.setColour (theme::textOnDark);
        g.setFont (theme::label (14.0f));
        g.drawText (label, image.getBounds(), juce::Justification::centred);
    }

    container->startDragging (description, this, juce::ScaledImage (image), true);
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    zoomToFit();
}

bool WaveformView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (processor.getLoader().isSupportedFile (juce::File (f)))
            return true;

    return false;
}

void WaveformView::fileDragEnter (const juce::StringArray&, int, int) { dragHover = true; repaint(); }
void WaveformView::fileDragExit (const juce::StringArray&) { dragHover = false; repaint(); }

void WaveformView::filesDropped (const juce::StringArray& files, int, int)
{
    dragHover = false;

    // Each dropped file becomes a new source; the last one becomes active.
    // Sequential pad assignment for multi-file drops arrives with the pad grid (Phase 6).
    for (const auto& f : files)
    {
        juce::File file (f);

        if (processor.getLoader().isSupportedFile (file))
            processor.loadFile (file);
    }

    repaint();
}

} // namespace samplex


namespace samplex
{

void WaveformView::setAnalysis (const std::optional<core::SampleAnalysis>& a)
{
    std::size_t sig = 0;
    if (a)
        sig = std::hash<double>{} (a->bpm) ^ (a->hits.size() * 2654435761u) ^ std::hash<std::int64_t>{} (a->range.end) ^ (std::hash<std::int64_t>{} (a->firstBeat) << 1);
    if (sig == analysisSignature)
        return;
    analysisSignature = sig;
    transients.clear();
    beatFrames = 0.0;
    firstBeat = 0;
    if (a)
    {
        for (const auto& h : a->hits)
            transients.push_back (h.position);
        if (a->bpm > 0.0 && a->beatFrames > 0.0)
        {
            beatFrames = a->beatFrames;
            firstBeat = a->firstBeat;
        }
    }
    repaint();
}

core::SamplePosition WaveformView::snapPosition (core::SamplePosition pos, float maxPixels) const
{
    if (snap == Snap::off || snapBypass)
        return pos;

    const double framesPerPixel = static_cast<double> (viewLength) / static_cast<double> (juce::jmax (1, mainArea.getWidth()));
    const auto reach = static_cast<core::SamplePosition> (std::max (1.0, framesPerPixel * maxPixels));

    if (snap == Snap::transient)
    {
        core::SamplePosition best = pos, bestDist = reach + 1;
        for (const auto t : transients)
            if (const auto d = std::abs (t - pos); d < bestDist)
            {
                best = t;
                bestDist = d;
            }
        return best;
    }

    if (snap == Snap::beat)
    {
        if (beatFrames <= 0.0)
            return pos;
        // Quarter beats when zoomed in far enough to tell them apart, else beats.
        const double step = framesPerPixel * 12.0 < beatFrames / 4.0 ? beatFrames / 4.0 : beatFrames;
        const double k = std::round ((static_cast<double> (pos - firstBeat)) / step);
        const auto g = firstBeat + static_cast<core::SamplePosition> (std::llround (k * step));
        return std::abs (g - pos) <= reach ? juce::jmax<core::SamplePosition> (0, g) : pos;
    }

    // Zero crossing: nearest sign change on the first channel, at most 5 ms or the reach away.
    const auto* slot = processor.getActiveSlot();
    if (slot == nullptr || slot->asset == nullptr)
        return pos;
    const auto& asset = *slot->asset;
    const auto avail = asset.framesAvailable();
    const auto limit = std::min<core::SamplePosition> (reach, static_cast<core::SamplePosition> (asset.sampleRate() * 0.005));
    const float* x = asset.channel (0);
    for (core::SamplePosition d = 0; d <= limit; ++d)
        for (const auto c : { pos - d, pos + d })
            if (c > 0 && c < avail && ((x[c - 1] <= 0.0f && x[c] > 0.0f) || (x[c - 1] >= 0.0f && x[c] < 0.0f)))
                return c;
    return pos;
}

void WaveformView::drawGrid (juce::Graphics& g)
{
    const float top = static_cast<float> (mainArea.getY()), bottom = static_cast<float> (mainArea.getBottom());
    const double framesPerPixel = static_cast<double> (viewLength) / static_cast<double> (juce::jmax (1, mainArea.getWidth()));

    // Beat and bar grid from the measured tempo (4/4 assumed; the first strong hit is beat 1).
    if (beatFrames > 0.0 && beatFrames / framesPerPixel > 4.0)
    {
        const auto first = static_cast<long> (std::floor (static_cast<double> (viewStart - firstBeat) / beatFrames));
        const auto last = static_cast<long> (std::ceil (static_cast<double> (viewStart + viewLength - firstBeat) / beatFrames));
        g.setFont (theme::value (11.0f));
        for (long b = first; b <= last; ++b)
        {
            const double pos = static_cast<double> (firstBeat) + static_cast<double> (b) * beatFrames;
            if (pos < static_cast<double> (viewStart) || pos > static_cast<double> (viewStart + viewLength))
                continue;
            const float x = positionToX (pos);
            const bool bar = (b % 4 + 4) % 4 == 0;
            g.setColour (theme::textOnDark.withAlpha (bar ? 0.22f : 0.08f));
            g.drawVerticalLine (juce::roundToInt (x), top, bottom);
            if (bar && b >= 0)
            {
                g.setColour (theme::textOnDarkMuted);
                g.drawText (juce::String (b / 4 + 1), juce::Rectangle<float> (x + 3.0f, top + 2.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
            }
        }
    }

    // Transient markers: the hits the analysis actually found.
    if (! transients.empty())
    {
        g.setColour (theme::ledAmber.withAlpha (snap == Snap::transient ? 0.75f : 0.4f));
        for (const auto t : transients)
        {
            if (t < viewStart || t > viewStart + viewLength)
                continue;
            const float x = positionToX (static_cast<double> (t));
            juce::Path tri;
            tri.addTriangle (x - 3.5f, bottom - 1.0f, x + 3.5f, bottom - 1.0f, x, bottom - 7.0f);
            g.fillPath (tri);
        }
    }
}

} // namespace samplex


namespace samplex
{

core::SourceRange WaveformView::holdRange (core::SamplePosition pos) const
{
    const auto len = sourceLength();
    if (len <= 0)
        return {};
    const auto* slot = processor.getActiveSlot();
    const double rate = slot != nullptr && slot->asset != nullptr ? slot->asset->sampleRate() : 48000.0;
    const auto half = static_cast<core::SamplePosition> (rate * 0.5);
    pos = juce::jlimit<core::SamplePosition> (0, len - 1, pos);

    core::SamplePosition end = pos + half;
    switch (holdLength)
    {
        case HoldLength::nextHit:
        {
            const auto minGap = static_cast<core::SamplePosition> (rate * 0.03);
            core::SamplePosition next = -1;
            for (const auto t : transients)
                if (t > pos + minGap && (next < 0 || t < next))
                    next = t;
            end = next > 0 ? next : (beatFrames > 0.0 ? pos + static_cast<core::SamplePosition> (beatFrames) : pos + half);
            break;
        }
        case HoldLength::beat:  end = pos + (beatFrames > 0.0 ? static_cast<core::SamplePosition> (beatFrames) : half); break;
        case HoldLength::bar:   end = pos + (beatFrames > 0.0 ? static_cast<core::SamplePosition> (4.0 * beatFrames) : 4 * half); break;
        case HoldLength::halfSecond: break;
    }
    return { pos, juce::jlimit<core::SamplePosition> (pos + 1, len, end) };
}

void WaveformView::holdCreated()
{
    createByHold = false;
    selection.reset();
    dragMode = DragMode::none;
    repaint();
}

} // namespace samplex
