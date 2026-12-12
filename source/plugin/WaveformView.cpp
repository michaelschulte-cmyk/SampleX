#include "WaveformView.h"
#include "PluginProcessor.h"
#include "Theme.h"

namespace samplex
{

WaveformView::WaveformView (SampleXProcessor& p) : processor (p)
{
    startTimerHz (30);
}

void WaveformView::resized()
{
    auto b = getLocalBounds();
    overviewArea = b.removeFromBottom (28);
    b.removeFromBottom (6);
    mainArea = b;
}

void WaveformView::timerCallback()
{
    // Repaint when the waveform data changes (loading) or when voices are playing (cursors).
    const auto rev = processor.getWaveformRevision();
    bool playing = false;

    for (int i = 0; i < core::PreviewSampler::maxVoices; ++i)
        playing = playing || processor.getPreview().getPublishedPosition (i) >= 0.0;

    if (rev != lastRevision || playing)
    {
        lastRevision = rev;
        repaint();
    }
}

void WaveformView::clampView()
{
    const auto asset = processor.getCurrentAsset();

    if (asset == nullptr)
        return;

    const auto len = asset->lengthInFrames();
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

    const auto asset = processor.getCurrentAsset();
    const auto* cache = processor.getPeakCache();
    auto status = processor.getLoader().getStatus();

    if (asset == nullptr || cache == nullptr)
    {
        g.setColour (theme::textOnDark);
        g.setFont (juce::FontOptions (16.0f));
        const auto msg = status == AssetLoader::Status::failed ? processor.getLoader().getError()
                       : status == AssetLoader::Status::loading ? juce::String ("Opening file...")
                                                                : juce::String ("Drop an audio file here or click Load");
        g.drawFittedText (msg, mainArea.reduced (20), juce::Justification::centred, 3);
    }
    else
    {
        if (asset->id().value != lastAssetId)
        {
            lastAssetId = asset->id().value;
            viewStart = 0;
            viewLength = 0;
        }

        clampView();
        const core::SourceRange range { viewStart, viewStart + viewLength };
        const int numCh = asset->numChannels();
        auto area = mainArea.reduced (0, 6);
        const int laneHeight = area.getHeight() / juce::jmax (1, numCh);

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto lane = area.removeFromTop (laneHeight);
            g.setColour (theme::textOnDark.withAlpha (0.08f));
            g.drawHorizontalLine (lane.getCentreY(), static_cast<float> (lane.getX()), static_cast<float> (lane.getRight()));
            drawChannel (g, lane, ch, range, theme::cueOrange);
        }

        // Playback cursors (one per sounding voice).
        g.setColour (theme::ledAmber);

        for (int i = 0; i < core::PreviewSampler::maxVoices; ++i)
        {
            const auto pos = processor.getPreview().getPublishedPosition (i);

            if (pos >= static_cast<double> (viewStart) && pos < static_cast<double> (viewStart + viewLength))
                g.drawVerticalLine (juce::roundToInt (positionToX (pos)), static_cast<float> (mainArea.getY()), static_cast<float> (mainArea.getBottom()));
        }

        drawOverview (g, overviewArea);

        if (! asset->isComplete())
        {
            const auto pct = 100.0 * static_cast<double> (asset->framesAvailable()) / static_cast<double> (asset->lengthInFrames());
            g.setColour (theme::textOnDark);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("Loading " + juce::String (pct, 0) + " %", mainArea.reduced (10, 6), juce::Justification::topRight);
        }

        if (status == AssetLoader::Status::failed)
        {
            g.setColour (theme::cueRust);
            g.drawText (processor.getLoader().getError(), mainArea.reduced (10, 6), juce::Justification::bottomLeft);
        }
    }

    if (dragHover)
    {
        g.setColour (theme::ledAmber.withAlpha (0.8f));
        g.drawRoundedRectangle (mainArea.toFloat().reduced (1.0f), 6.0f, 2.0f);
    }
}

void WaveformView::drawChannel (juce::Graphics& g, juce::Rectangle<int> lane, int channel, core::SourceRange range, juce::Colour colour)
{
    const auto asset = processor.getCurrentAsset();
    const auto* cache = processor.getPeakCache();
    const int width = lane.getWidth();
    const float mid = static_cast<float> (lane.getCentreY());
    const float half = static_cast<float> (lane.getHeight()) * 0.5f - 1.0f;

    if (range.length() <= width / 2)
    {
        // Sample level: draw the actual sample values as connected points.
        const float* data = asset->channel (channel);
        const auto end = juce::jmin (range.end, cache->framesCovered());
        juce::Path path;
        bool started = false;

        for (auto i = range.start; i < end; ++i)
        {
            const float x = positionToX (static_cast<double> (i) + 0.5);
            const float y = mid - juce::jlimit (-1.0f, 1.0f, data[i]) * half;

            if (! started) { path.startNewSubPath (x, y); started = true; }
            else            path.lineTo (x, y);

            g.setColour (colour);
            g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
        }

        g.setColour (colour.withAlpha (0.7f));
        g.strokePath (path, juce::PathStrokeType (1.2f));
        return;
    }

    cache->query (channel, range, width, scratch);
    g.setColour (colour);

    for (int x = 0; x < width; ++x)
    {
        const auto& m = scratch[static_cast<size_t> (x)];
        const float top = mid - juce::jlimit (-1.0f, 1.0f, m.max) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 1.0f, m.min) * half;
        g.fillRect (static_cast<float> (lane.getX() + x), top, 1.0f, juce::jmax (1.0f, bottom - top));
    }
}

void WaveformView::drawOverview (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto asset = processor.getCurrentAsset();
    const auto* cache = processor.getPeakCache();
    const auto len = asset->lengthInFrames();
    cache->query (0, { 0, len }, area.getWidth(), scratch);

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
    if (processor.getCurrentAsset() == nullptr)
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

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragStartView = viewStart;

    if (overviewArea.contains (e.getPosition()))
        mouseDrag (e);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    const auto asset = processor.getCurrentAsset();

    if (asset == nullptr)
        return;

    if (overviewArea.contains (e.getMouseDownPosition()))
    {
        const auto frac = static_cast<double> (e.x - overviewArea.getX()) / static_cast<double> (juce::jmax (1, overviewArea.getWidth()));
        viewStart = static_cast<core::SamplePosition> (frac * static_cast<double> (asset->lengthInFrames())) - viewLength / 2;
    }
    else
    {
        const auto framesPerPixel = static_cast<double> (viewLength) / static_cast<double> (juce::jmax (1, mainArea.getWidth()));
        viewStart = dragStartView - static_cast<core::SamplePosition> (e.getDistanceFromDragStartX() * framesPerPixel);
    }

    clampView();
    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    viewStart = 0;
    viewLength = 0;
    clampView();
    repaint();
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

    // Phase 3 holds one source. Multi-file drops onto pads arrive with the pad grid (Phase 6).
    for (const auto& f : files)
    {
        juce::File file (f);

        if (processor.getLoader().isSupportedFile (file))
        {
            processor.loadFile (file);
            break;
        }
    }

    repaint();
}

} // namespace samplex
