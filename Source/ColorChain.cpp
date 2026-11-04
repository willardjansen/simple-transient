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

#include "ColorChain.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float pi = 3.14159265358979f;
    constexpr float tiltPivotHz = 1000.0f;
    constexpr float dcBlockHz = 10.0f;

    // The filter is "Off" from here up, and fades to the dry signal over the half-octave
    // below it.
    constexpr float filterOpenHz = 20000.0f;
    constexpr float filterFadeFromHz = 14000.0f;

    // Drive fades in over its first dB, so turning it up from 0 never clicks.
    constexpr float driveFadeDb = 1.0f;

    inline float dbToGain (float db) noexcept   { return std::exp (db * 0.11512925f); }
}

void ColorChain::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    // TPT (bilinear) one-pole: its low and high halves stay 90 degrees apart at every
    // frequency, so the tilt is symmetric: +6 dB lifts the top as much as -6 dB cuts it.
    const auto g = std::tan (pi * tiltPivotHz / (float) sampleRate);
    tiltCoeff = g / (1.0f + g);
    dcCoeff = 1.0f - 2.0f * pi * dcBlockHz / (float) sampleRate;
    maxCutoff = std::min (filterOpenHz, 0.45f * (float) sampleRate);
    reset();
}

void ColorChain::reset()
{
    state = {};
}

float ColorChain::saturate (float x, int type) noexcept
{
    switch (type)
    {
        case tube:
            // Clips lower on the negative side: even harmonics, like an overdriven valve.
            return x >= 0.0f ? std::tanh (x) : 0.7f * std::tanh (x / 0.7f);

        case hard:
            return std::clamp (x, -1.0f, 1.0f);

        case fold:
            return std::sin (x);

        case soft:
        default:
            return std::tanh (x);
    }
}

void ColorChain::process (float* frame, int numChannels, const Controls& c) noexcept
{
    // ---------------------------------------------------------------- shared setup
    const auto driveBlend = std::clamp (c.driveDb / driveFadeDb, 0.0f, 1.0f);
    const auto driveGain = dbToGain (c.driveDb);
    const auto driveComp = 1.0f / std::sqrt (driveGain);   // makes up half the drive

    const auto toneHigh = dbToGain (c.toneDb * 0.5f);
    const auto toneLow = 1.0f / toneHigh;

    const auto cutoff = std::clamp (c.cutoffHz, 20.0f, maxCutoff);
    const auto open = std::clamp ((std::log2 (c.cutoffHz) - std::log2 (filterFadeFromHz))
                                      / (std::log2 (filterOpenHz) - std::log2 (filterFadeFromHz)),
                                  0.0f, 1.0f);

    // Zavalishin's TPT state-variable filter: stable under per-sample cutoff changes.
    const auto g = std::tan (pi * cutoff / (float) sampleRate);
    const auto q = 0.707f + c.resonance * c.resonance * 7.0f;
    const auto k = 1.0f / q;
    const auto a1 = 1.0f / (1.0f + g * (g + k));
    const auto a2 = g * a1;
    const auto a3 = g * a2;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& s = state[(size_t) ch];
        auto x = frame[ch];

        // ---------------------------------------------------------------- drive
        // The difference the saturator makes, DC-blocked (Tube is asymmetric) and added
        // back. With no drive the difference is zero and the input passes untouched.
        const auto diff = driveBlend * (saturate (x * driveGain, c.satType) * driveComp - x);
        s.dcOut = diff - s.dcIn + dcCoeff * s.dcOut;
        s.dcIn = diff;
        x += s.dcOut;

        // ---------------------------------------------------------------- tone
        const auto tv = tiltCoeff * (x - s.tiltLow);
        const auto low = tv + s.tiltLow;
        s.tiltLow = low + tv;
        x = low * toneLow + (x - low) * toneHigh;

        // ---------------------------------------------------------------- low-pass
        const auto v3 = x - s.ic2;
        const auto v1 = a1 * s.ic1 + a2 * v3;
        const auto v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
        s.ic1 = 2.0f * v1 - s.ic1;
        s.ic2 = 2.0f * v2 - s.ic2;
        x = v2 + open * (x - v2);

        frame[ch] = x;
    }

    // -------------------------------------------------------------------- width
    if (numChannels == 2 && c.width != 1.0f)
    {
        const auto mid = 0.5f * (frame[0] + frame[1]);
        const auto side = 0.5f * (frame[0] - frame[1]) * c.width;
        frame[0] = mid + side;
        frame[1] = mid - side;
    }
}
