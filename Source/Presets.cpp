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

#include "Presets.h"

#include <initializer_list>
#include <iterator>
#include <utility>

namespace
{
    struct Preset
    {
        const char* name;
        std::initializer_list<std::pair<const char*, float>> values;   // real units
    };

    // Values are in the parameters' own units: dB, ms, Hz, %, or a choice index.
    const Preset presets[] = {
        { "Init", {} },

        { "Punchy Drums", {
            { "atk_gain", 6.0f }, { "atk_drive", 4.0f }, { "tail_gain", -4.0f },
            { "attack_time", 12.0f }, { "body_time", 120.0f } } },

        { "Tight Kick", {
            { "atk_gain", 4.0f }, { "body_gain", -1.0f }, { "tail_gain", -14.0f },
            { "body_time", 80.0f }, { "tail_cutoff", 4000.0f } } },

        { "Crunchy Attack", {
            { "atk_drive", 15.0f }, { "atk_tone", 4.0f }, { "body_drive", 3.0f },
            { "tail_tone", -3.0f }, { "sat_type", 1.0f }, { "attack_time", 20.0f } } },

        { "Soft Smack", {
            { "atk_gain", -6.0f }, { "tail_gain", 3.0f }, { "attack_time", 25.0f } } },

        { "Lo-Fi Tail", {
            { "tail_cutoff", 2500.0f }, { "tail_drive", 9.0f }, { "tail_tone", -4.0f },
            { "resonance", 30.0f }, { "body_cutoff", 8000.0f } } },

        { "Wide Tail", {
            { "atk_width", 60.0f }, { "tail_width", 160.0f }, { "tail_gain", 2.0f },
            { "body_time", 100.0f } } },

        { "Multiband Punch", {
            { "multiband", 1.0f }, { "amt_low", 130.0f }, { "amt_high", 60.0f },
            { "atk_gain", 5.0f }, { "tail_gain", -3.0f } } },
    };
}

int Presets::count()
{
    return (int) std::size (presets);
}

juce::String Presets::name (int index)
{
    return juce::isPositiveAndBelow (index, count()) ? presets[index].name : "";
}

void Presets::apply (juce::AudioProcessorValueTreeState& apvts, int index)
{
    if (! juce::isPositiveAndBelow (index, count()))
        return;

    const auto& preset = presets[index];

    for (auto* p : apvts.processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);

        if (ranged == nullptr)
            continue;

        auto normalised = ranged->getDefaultValue();

        for (const auto& [id, real] : preset.values)
            if (ranged->getParameterID() == id)
                normalised = ranged->convertTo0to1 (real);

        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost (normalised);
        ranged->endChangeGesture();
    }
}
