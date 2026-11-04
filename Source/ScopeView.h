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

#pragma once

#include "FrozenPreview.h"
#include "ShaperEngine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

class SimpleTransientAudioProcessor;

//==============================================================================
/** The display, in two modes.

    Live: a scrolling picture of the last couple of seconds, from the engine's scope
    feed. Input level dim, output bright, the stage as a coloured band behind, the stage
    gain as a line, and a tick where each hit was found.

    Frozen: the last couple of seconds of *input* are captured and re-run through the
    current settings every time a control changes, so moving a knob reshapes the picture.
    Input and output get a lane each, on one scale; the wheel zooms, dragging pans,
    double-click fits, and hovering reads out the stage, gain and levels.
*/
class ScopeView final : public juce::Component
{
public:
    // Inline here rather than defined in ScopeView.cpp: another file copying them at
    // static-init time could otherwise get them before they exist (transparent).
    static inline const juce::Colour attackColour { 0xffe8b04a };
    static inline const juce::Colour bodyColour   { 0xffd86a5a };
    static inline const juce::Colour tailColour   { 0xff4a9fb0 };

    explicit ScopeView (SimpleTransientAudioProcessor&);
    ~ScopeView() override;

    /** Pulls new scope data (live), or the capture and any re-render (frozen). Called
        from the editor's timer. */
    void update();

    void setFrozen (bool);
    bool isFrozen() const noexcept    { return mode != Mode::live; }
    std::function<void (bool)> onFreezeChanged;

    /** Where the readout sits, in pixels; -1 hides it. The mouse sets it. */
    void setReadoutX (int x)          { mouseX = x; repaint(); }

    /** Zooms the frozen view around a pixel position. factor < 1 zooms in. */
    void zoomAround (int x, double factor);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Mode { live, waiting, frozen };

    void paintLive (juce::Graphics&);
    void paintLiveReadout (juce::Graphics&, int visible, int offset);
    void paintFrozen (juce::Graphics&);
    void paintLegend (juce::Graphics&, const juce::String& hint);
    void paintReadoutBox (juce::Graphics&, const juce::StringArray& lines);

    std::vector<float> parameterSnapshot() const;
    void clampView();

    SimpleTransientAudioProcessor& processor;
    Mode mode = Mode::live;

    // Live.
    static constexpr int historySize = 2048;
    std::vector<ShaperEngine::ScopeFrame> history;
    std::vector<ShaperEngine::ScopeFrame> incoming;
    int writeIndex = 0;

    // Frozen.
    FrozenPreview preview;
    std::vector<float> renderedWith;
    double viewStart = 0.0, viewSpan = 0.0;   // in samples
    double dragStartView = 0.0;
    int dragStartX = 0;

    struct Column
    {
        float inMin = 0, inMax = 0, outMin = 0, outMax = 0;
        float attack = 0, body = 0, gainDb = 0;
        bool hit = false;
        bool valid = false;
    };
    std::vector<Column> columns;

    int mouseX = -1;
    int waitTicks = 0;
};
