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

#include <array>

//==============================================================================
/** The colour half of the plug-in: saturation, tone tilt, low-pass and stereo width,
    every one of them modulated sample by sample as a hit moves through its stages.

    Everything is chosen so that it can change on every sample without clicks or
    coefficient recalculation, and so that the neutral setting (no drive, flat tone,
    filter open, 100% width) passes audio through untouched:
    - the saturator adds a DC-blocked *difference*, so with no drive nothing is added;
    - the tilt splits with a one-pole, whose two halves sum back to the input;
    - the filter blends to the dry signal over its top half-octave, so "Off" is exact.
*/
class ColorChain
{
public:
    enum SatType { soft = 0, tube, hard, fold, numSatTypes };

    /** The controls for one sample, already blended across the stages. */
    struct Controls
    {
        float driveDb = 0.0f;
        float toneDb = 0.0f;
        float cutoffHz = 20000.0f;
        float width = 1.0f;
        float resonance = 0.0f;   // 0..1
        int satType = soft;
    };

    void prepare (double sampleRate);
    void reset();

    /** Processes one frame in place. numChannels is 1 or 2. */
    void process (float* frame, int numChannels, const Controls&) noexcept;

    static float saturate (float x, int type) noexcept;

private:
    struct ChannelState
    {
        float tiltLow = 0.0f;
        float ic1 = 0.0f, ic2 = 0.0f;     // filter integrators
        float dcIn = 0.0f, dcOut = 0.0f;  // the saturation difference's DC blocker
    };

    double sampleRate = 44100.0;
    float tiltCoeff = 0.0f;
    float dcCoeff = 0.0f;
    float maxCutoff = 20000.0f;
    std::array<ChannelState, 2> state {};
};
