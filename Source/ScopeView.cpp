/*
    Simple Transient -- a transient shaper that colours each stage of a hit.
    Copyright (C) 2026 Willard Jansen

    This program is free software: you can redistribute it and/or modify it under the
    terms of the GNU Affero General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
    PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License along with
    this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "ScopeView.h"
#include "PluginProcessor.h"

#include <cmath>

namespace
{
    constexpr float floorDb = -48.0f;
    constexpr float gainRangeDb = 24.0f;
    constexpr int legendHeight = 20;
    constexpr int rulerHeight = 14;
    constexpr double minSpanSamples = 64.0;

    // Ticks while waiting for the audio thread to let go of the capture. Cubase can stop
    // calling a plugin that receives silence, and then no acknowledgement ever comes;
    // nothing is writing the capture then either, so it is copied anyway.
    constexpr int maxWaitTicks = 10;

    const juce::Colour backgroundColour { 0xff15181b };

    /** 0..1 for the live level display, on a dB scale so quiet tails stay visible. */
    float levelToHeight (float peak)
    {
        const auto db = juce::Decibels::gainToDecibels (peak, floorDb);
        return juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb);
    }

    juce::Colour stageTint (float attack, float body)
    {
        if (attack + body < 0.01f)
            return ScopeView::tailColour;

        const auto stage = ScopeView::attackColour.interpolatedWith (ScopeView::bodyColour,
                                                                      body / juce::jmax (0.001f, attack + body));
        return stage.interpolatedWith (ScopeView::tailColour, juce::jlimit (0.0f, 1.0f, 1.0f - attack - body));
    }

    const char* stageName (float attack, float body)
    {
        const auto tail = juce::jmax (0.0f, 1.0f - attack - body);
        return attack >= body && attack >= tail ? "Attack" : body >= tail ? "Body" : "Tail";
    }

    juce::String dbText (float peak)
    {
        return peak < 1.0e-5f ? juce::String ("-inf") : juce::String (juce::Decibels::gainToDecibels (peak), 1);
    }

    juce::String signedDb (float db)
    {
        return (db >= 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
    }

}

//==============================================================================
ScopeView::ScopeView (SimpleTransientAudioProcessor& p)
    : processor (p),
      history ((size_t) historySize),
      incoming ((size_t) ShaperEngine::scopeFifoSize)
{
    setOpaque (true);
}

ScopeView::~ScopeView()
{
    // Closing the window while frozen must not leave the capture stopped.
    processor.setCaptureHold (false);
}

std::vector<float> ScopeView::parameterSnapshot() const
{
    std::vector<float> values;

    for (auto* param : processor.getParameters())
        values.push_back (param->getValue());

    return values;
}

void ScopeView::update()
{
    // Always drain the engine, so going back to live shows the present, not a backlog.
    const auto n = processor.getEngine().readScope (incoming.data(), (int) incoming.size());

    if (mode == Mode::live)
    {
        for (int i = 0; i < n; ++i)
        {
            history[(size_t) writeIndex] = incoming[(size_t) i];
            writeIndex = (writeIndex + 1) % historySize;
        }

        if (n > 0)
            repaint();

        return;
    }

    if (mode == Mode::waiting)
    {
        SimpleTransientAudioProcessor::Capture capture;

        if (! processor.copyCapture (capture, ++waitTicks > maxWaitTicks))
        {
            repaint();
            return;
        }

        preview.load (std::move (capture));
        renderedWith.clear();
        viewSpan = 0.0;
        mode = Mode::frozen;
    }

    // Frozen: re-render whenever any parameter has moved.
    auto now = parameterSnapshot();

    if (now != renderedWith)
    {
        const auto source = (int) processor.apvts.getRawParameterValue ("source")->load();
        const auto lookaheadIndex = (int) processor.apvts.getRawParameterValue ("lookahead")->load();
        const auto lookahead = (int) std::round (SimpleTransientAudioProcessor::lookaheadMs (lookaheadIndex)
                                                 * 0.001 * preview.getSampleRate());

        preview.render (processor.readSettings(), source, lookahead);
        renderedWith = std::move (now);

        if (viewSpan <= 0.0)
        {
            viewStart = 0.0;
            viewSpan = preview.getLength();
        }

        clampView();
        repaint();
    }
}

void ScopeView::setFrozen (bool shouldFreeze)
{
    if (shouldFreeze == isFrozen())
        return;

    if (shouldFreeze)
    {
        processor.setCaptureHold (true);
        waitTicks = 0;
        mode = Mode::waiting;
    }
    else
    {
        processor.setCaptureHold (false);
        preview.clear();
        mode = Mode::live;
    }

    if (onFreezeChanged)
        onFreezeChanged (shouldFreeze);

    repaint();
}

//==============================================================================
void ScopeView::clampView()
{
    const auto length = (double) preview.getLength();

    if (length <= 0.0)
        return;

    viewSpan = juce::jlimit (juce::jmin (minSpanSamples, length), length, viewSpan);
    viewStart = juce::jlimit (0.0, length - viewSpan, viewStart);
}

void ScopeView::zoomAround (int x, double factor)
{
    if (mode != Mode::frozen || getWidth() <= 0)
        return;

    const auto anchor = viewStart + viewSpan * x / getWidth();
    viewSpan *= factor;
    clampView();
    viewStart = anchor - viewSpan * x / getWidth();
    clampView();
    repaint();
}

void ScopeView::mouseDown (const juce::MouseEvent& e)
{
    mouseX = e.x;

    if (mode == Mode::live)
    {
        setFrozen (true);
        return;
    }

    dragStartX = e.x;
    dragStartView = viewStart;
}

void ScopeView::mouseDrag (const juce::MouseEvent& e)
{
    if (mode != Mode::frozen || getWidth() <= 0)
        return;

    mouseX = e.x;
    viewStart = dragStartView - (e.x - dragStartX) * viewSpan / getWidth();
    clampView();
    repaint();
}

void ScopeView::mouseDoubleClick (const juce::MouseEvent&)
{
    if (mode != Mode::frozen)
        return;

    viewStart = 0.0;
    viewSpan = preview.getLength();
    repaint();
}

void ScopeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY != 0.0f)
        zoomAround (e.x, wheel.deltaY > 0.0f ? 0.8 : 1.25);
}

void ScopeView::mouseMove (const juce::MouseEvent& e)
{
    mouseX = e.x;

    if (mode == Mode::frozen)
        repaint();
}

void ScopeView::mouseExit (const juce::MouseEvent&)
{
    mouseX = -1;

    if (mode == Mode::frozen)
        repaint();
}

//==============================================================================
void ScopeView::paint (juce::Graphics& g)
{
    g.fillAll (backgroundColour);

    if (mode == Mode::frozen && preview.getLength() > 0)
        paintFrozen (g);
    else
        paintLive (g);

    const auto bounds = getLocalBounds().toFloat();

    if (mode != Mode::live)
    {
        g.setColour (attackColour.withAlpha (0.8f));
        g.drawRect (bounds, 2.0f);
    }
    else
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRect (bounds, 1.0f);
    }
}

void ScopeView::paintLegend (juce::Graphics& g, const juce::String& hint)
{
    g.setFont (juce::FontOptions (12.0f));
    auto legend = getLocalBounds().toFloat().reduced (8.0f, 2.0f).removeFromBottom ((float) legendHeight - 4.0f);

    const std::pair<const char*, juce::Colour> keys[] = {
        { "Attack", attackColour }, { "Body", bodyColour }, { "Tail", tailColour }
    };

    for (const auto& [name, colour] : keys)
    {
        auto item = legend.removeFromLeft (64.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (item.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 10.0f), 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawText (name, item.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
    }

    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawText ("line = stage gain", legend.removeFromLeft (120.0f), juce::Justification::centredLeft);
    g.drawText (hint, legend, juce::Justification::centredRight);
}

void ScopeView::paintReadoutBox (juce::Graphics& g, const juce::StringArray& lines)
{
    const auto boxWidth = 230;
    const auto boxHeight = 10 + 16 * lines.size();
    auto boxX = mouseX + 12;

    if (boxX + boxWidth > getWidth() - 4)
        boxX = mouseX - 12 - boxWidth;

    const juce::Rectangle<int> box (boxX, 8, boxWidth, boxHeight);
    g.setColour (juce::Colour (0xee15181b));
    g.fillRoundedRectangle (box.toFloat(), 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawRoundedRectangle (box.toFloat(), 4.0f, 1.0f);

    g.setFont (juce::FontOptions (12.5f));
    auto text = box.reduced (8, 5);

    for (int i = 0; i < lines.size(); ++i)
    {
        g.setColour (i == 0 ? juce::Colours::white : juce::Colours::white.withAlpha (0.75f));
        g.drawText (lines[i], text.removeFromTop (16), juce::Justification::centredLeft);
    }
}

//==============================================================================
void ScopeView::paintLive (juce::Graphics& g)
{
    const auto width = getWidth();
    const auto height = (float) (getHeight() - legendHeight);
    const auto centre = height * 0.5f;

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawHorizontalLine ((int) centre, 0.0f, (float) width);

    for (auto db : { -12.0f, 12.0f })
        g.drawHorizontalLine ((int) (centre - db / gainRangeDb * centre), 0.0f, (float) width);

    const auto visible = juce::jmin (width, historySize);
    const auto offset = width - visible;   // right-aligned: newest at the right edge

    juce::Path gainLine;

    for (int x = 0; x < visible; ++x)
    {
        const auto index = (writeIndex - visible + x + historySize) % historySize;
        const auto& f = history[(size_t) index];
        const auto px = (float) (offset + x);

        const auto tail = juce::jlimit (0.0f, 1.0f, 1.0f - f.attack - f.body);
        g.setColour (stageTint (f.attack, f.body).withAlpha (0.42f * (f.attack + f.body) + 0.10f * tail));
        g.fillRect (px, 0.0f, 1.0f, height);

        const auto inH = levelToHeight (f.inPeak) * centre;
        const auto outH = levelToHeight (f.outPeak) * centre;

        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRect (px, centre - inH, 1.0f, inH * 2.0f);

        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.fillRect (px, centre - outH, 1.0f, 1.5f);
        g.fillRect (px, centre + outH - 1.5f, 1.0f, 1.5f);

        if (f.trigger)
        {
            g.setColour (attackColour);
            g.fillRect (px, 0.0f, 1.0f, 8.0f);
        }

        const auto gy = juce::jlimit (1.0f, height - 1.0f, centre - f.gainDb / gainRangeDb * centre);

        if (x == 0)
            gainLine.startNewSubPath (px, gy);
        else
            gainLine.lineTo (px, gy);
    }

    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.strokePath (gainLine, juce::PathStrokeType (1.5f));

    if (mode == Mode::waiting)
    {
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("Capturing...", getLocalBounds(), juce::Justification::centred);
    }

    paintLegend (g, "click to freeze and zoom in");
}

//==============================================================================
void ScopeView::paintFrozen (juce::Graphics& g)
{
    const auto width = getWidth();
    const auto length = preview.getLength();
    const auto sampleRate = preview.getSampleRate();

    auto area = getLocalBounds();
    area.removeFromBottom (legendHeight);
    const auto ruler = area.removeFromBottom (rulerHeight);
    const auto inLane = area.removeFromTop (area.getHeight() * 2 / 5).reduced (0, 2);
    const auto outLane = area.reduced (0, 2);

    // ---------------------------------------------------------------- columns
    columns.assign ((size_t) width, {});
    const auto spp = viewSpan / juce::jmax (1, width);
    float peak = 1.0e-6f;

    for (int x = 0; x < width; ++x)
    {
        const auto s0 = viewStart + x * spp;
        auto i0 = (int) std::floor (s0);
        auto i1 = juce::jmax (i0 + 1, (int) std::floor (s0 + spp));
        i0 = juce::jlimit (0, length, i0);
        i1 = juce::jlimit (0, length, i1);

        if (i1 <= i0)
            continue;

        auto& c = columns[(size_t) x];
        c.inMin = c.outMin = 1.0e9f;
        c.inMax = c.outMax = -1.0e9f;

        // Starting one sample back joins each column to the last, so zoomed-in
        // waveforms read as lines, not dots.
        for (int i = juce::jmax (0, i0 - 1); i < i1; ++i)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto vi = preview.in (ch, i);
                const auto vo = preview.out (ch, i);
                c.inMin = juce::jmin (c.inMin, vi);
                c.inMax = juce::jmax (c.inMax, vi);
                c.outMin = juce::jmin (c.outMin, vo);
                c.outMax = juce::jmax (c.outMax, vo);
            }
        }

        for (int i = i0; i < i1; ++i)
        {
            c.attack += preview.attack (i);
            c.body += preview.body (i);
            c.gainDb += preview.gainDb (i);
            c.hit = c.hit || preview.hit (i);
        }

        const auto n = (float) (i1 - i0);
        c.attack /= n;
        c.body /= n;
        c.gainDb /= n;
        c.valid = true;

        peak = juce::jmax (peak, juce::jmax (std::abs (c.inMin), std::abs (c.inMax)),
                                 juce::jmax (std::abs (c.outMin), std::abs (c.outMax)));
    }

    // One scale for both lanes, fitted to the loudest thing in view, so a boost in the
    // output is visibly bigger than the input.
    const auto halfIn = inLane.getHeight() * 0.5f;
    const auto halfOut = outLane.getHeight() * 0.5f;
    const auto halfMin = juce::jmin (halfIn, halfOut);
    const auto scale = halfMin * 0.95f / peak;
    const auto inCentre = (float) inLane.getCentreY();
    const auto outCentre = (float) outLane.getCentreY();

    // ---------------------------------------------------------------- lanes
    g.setColour (juce::Colours::white.withAlpha (0.03f));
    g.fillRect (inLane);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawHorizontalLine ((int) inCentre, 0.0f, (float) width);
    g.drawHorizontalLine ((int) outCentre, 0.0f, (float) width);

    juce::Path gainLine;
    bool started = false;

    for (int x = 0; x < width; ++x)
    {
        const auto& c = columns[(size_t) x];

        if (! c.valid)
            continue;

        const auto px = (float) x;
        const auto tint = stageTint (c.attack, c.body);
        const auto tail = juce::jlimit (0.0f, 1.0f, 1.0f - c.attack - c.body);

        // Stage behind the output lane.
        g.setColour (tint.withAlpha (0.22f * (c.attack + c.body) + 0.07f * tail));
        g.fillRect (px, (float) outLane.getY(), 1.0f, (float) outLane.getHeight());

        // Input.
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillRect (px, inCentre - c.inMax * scale, 1.0f, juce::jmax (1.0f, (c.inMax - c.inMin) * scale));

        // Output, coloured by stage, with the input's outline behind it for comparison.
        g.setColour (tint.brighter (0.2f).withAlpha (0.9f));
        g.fillRect (px, outCentre - c.outMax * scale, 1.0f, juce::jmax (1.0f, (c.outMax - c.outMin) * scale));

        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (px, outCentre - c.inMax * scale, 1.0f, 1.0f);
        g.fillRect (px, outCentre - c.inMin * scale, 1.0f, 1.0f);

        if (c.hit)
        {
            g.setColour (attackColour.withAlpha (0.8f));
            g.fillRect (px, (float) inLane.getY(), 1.0f, (float) (outLane.getBottom() - inLane.getY()));
        }

        const auto gy = juce::jlimit ((float) outLane.getY() + 1.0f, (float) outLane.getBottom() - 1.0f,
                                      outCentre - c.gainDb / gainRangeDb * halfOut);

        if (! started)
        {
            gainLine.startNewSubPath (px, gy);
            started = true;
        }
        else
        {
            gainLine.lineTo (px, gy);
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.strokePath (gainLine, juce::PathStrokeType (1.5f));

    // ---------------------------------------------------------------- labels
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.drawText ("IN", inLane.reduced (8, 4), juce::Justification::topLeft);
    g.drawText ("OUT", outLane.reduced (8, 4), juce::Justification::topLeft);

    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("scale: peak " + dbText (peak) + " dBFS", inLane.reduced (8, 4), juce::Justification::topRight);

    // ---------------------------------------------------------------- time ruler
    {
        const auto msPerPixel = viewSpan / sampleRate * 1000.0 / juce::jmax (1, width);
        double step = 1.0;

        for (auto candidate : { 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0 })
        {
            step = candidate;
            if (candidate / msPerPixel >= 90.0)
                break;
        }

        const auto startMs = viewStart / sampleRate * 1000.0;
        g.setFont (juce::FontOptions (10.5f));

        for (auto t = std::ceil (startMs / step) * step; ; t += step)
        {
            const auto x = (float) ((t - startMs) / msPerPixel);

            if (x > (float) width)
                break;

            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.fillRect (x, (float) ruler.getY(), 1.0f, 4.0f);
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.drawText (juce::String (t, step < 1.0 ? 1 : 0) + " ms",
                        juce::Rectangle<float> (x + 3.0f, (float) ruler.getY(), 70.0f, (float) rulerHeight),
                        juce::Justification::centredLeft);
        }
    }

    // ---------------------------------------------------------------- readout
    if (juce::isPositiveAndBelow (mouseX, width) && columns[(size_t) mouseX].valid)
    {
        const auto& c = columns[(size_t) mouseX];

        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawVerticalLine (mouseX, (float) inLane.getY(), (float) outLane.getBottom());

        const auto inPeak = juce::jmax (std::abs (c.inMin), std::abs (c.inMax));
        const auto outPeak = juce::jmax (std::abs (c.outMin), std::abs (c.outMax));
        const auto ms = (viewStart + mouseX * spp) / sampleRate * 1000.0;

        juce::StringArray lines;
        lines.add (juce::String (stageName (c.attack, c.body)) + "   at " + juce::String (ms, 1) + " ms");
        lines.add ("Stage gain  " + signedDb (c.gainDb));
        lines.add ("In  " + dbText (inPeak) + " dB    Out  " + dbText (outPeak) + " dB");

        if (inPeak > 1.0e-5f && outPeak > 1.0e-5f)
            lines.add ("Change  " + signedDb (juce::Decibels::gainToDecibels (outPeak / inPeak)));

        paintReadoutBox (g, lines);
    }

    paintLegend (g, "FROZEN: knobs re-render it  -  wheel zoom, drag pan, double-click fit");
}
