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

#include <juce_audio_processors/juce_audio_processors.h>

/** Factory presets. Each starts from every parameter at its default, then sets a few. */
namespace Presets
{
    int count();
    juce::String name (int index);

    /** Sets every parameter, as gestures, so hosts record it as one change. */
    void apply (juce::AudioProcessorValueTreeState&, int index);
}
