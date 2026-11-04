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

#include "PluginProcessor.h"

#include <memory>
#include <vector>

//==============================================================================
/** The frozen display's audio: a captured stretch of raw input, re-run through its own
    engine with whatever the settings are now. UI thread only.

    The first half-second of the capture is pre-roll, so the detector and smoothing
    have settled by the time the shown part starts. With lookahead, output and stage
    data are read that many samples later, so every index lines up with the input.
*/
class FrozenPreview
{
public:
    FrozenPreview();
    ~FrozenPreview();

    void load (SimpleTransientAudioProcessor::Capture&&);
    bool isLoaded() const noexcept            { return length > 0; }
    void clear();

    void render (const ShaperEngine::Settings&, int source, int lookaheadSamples);

    /** Samples shown, and the rate they're at. */
    int getLength() const noexcept            { return length; }
    double getSampleRate() const noexcept     { return capture.sampleRate; }

    // Index 0 .. getLength() - 1, input time.
    float in (int channel, int i) const noexcept    { return capture.main.getSample (channel, start + i); }
    float out (int channel, int i) const noexcept   { return output.getSample (channel, start + shift + i); }
    float attack (int i) const noexcept             { return probeAttack[(size_t) (start + shift + i)]; }
    float body (int i) const noexcept               { return probeBody[(size_t) (start + shift + i)]; }
    float gainDb (int i) const noexcept             { return probeGain[(size_t) (start + shift + i)]; }
    bool hit (int i) const noexcept                 { return probeHits[(size_t) (start + shift + i)] != 0; }

private:
    SimpleTransientAudioProcessor::Capture capture;
    std::unique_ptr<ShaperEngine> engine;
    juce::AudioBuffer<float> output;
    std::vector<float> probeAttack, probeBody, probeGain;
    std::vector<uint8_t> probeHits;

    int start = 0;    // pre-roll
    int shift = 0;    // lookahead
    int length = 0;
};
