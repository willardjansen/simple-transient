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
#include "ScopeView.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <memory>
#include <vector>

//==============================================================================
class SimpleTransientAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                  private juce::Timer
{
public:
    explicit SimpleTransientAudioProcessorEditor (SimpleTransientAudioProcessor&);
    ~SimpleTransientAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    /** A rotary knob with its caption, attached to one parameter. */
    struct Knob
    {
        juce::Slider slider;
        juce::Label caption;
        std::unique_ptr<SliderAttachment> attachment;
    };

    struct Combo
    {
        juce::ComboBox box;
        juce::Label caption;
        std::unique_ptr<ComboAttachment> attachment;
    };

    Knob& addKnob (const juce::String& paramId, const juce::String& caption,
                   juce::Colour, const juce::String& tooltip);
    void addCombo (Combo&, const juce::String& paramId, const juce::String& caption,
                   const juce::StringArray& items, const juce::String& tooltip);

    static void placeKnob (Knob&, juce::Rectangle<int>);
    static void placeCombo (Combo&, juce::Rectangle<int>);

    void timerCallback() override;

    SimpleTransientAudioProcessor& processor;

    ScopeView scope;

    juce::ComboBox presetBox;
    juce::TextButton freezeButton { "Freeze" };
    juce::Label status;

    // Per stage: Time (Attack and Body only), Gain, Drive, Tone, Cutoff, Width.
    static constexpr int knobsPerStage = 6;
    std::array<std::array<Knob*, knobsPerStage>, ShaperEngine::numStages> stageKnobs {};
    juce::Label tailTimeNote;

    Knob* sensitivityKnob = nullptr;
    Knob* retriggerKnob = nullptr;
    Knob* smoothKnob = nullptr;
    Combo sourceCombo, lookaheadCombo;

    juce::ToggleButton bandsButton { "Bands" };
    std::unique_ptr<ButtonAttachment> bandsAttachment;
    std::array<Knob*, 5> bandKnobs {};   // low crossover, high crossover, low, mid, high

    Combo satCombo;
    Knob* resonanceKnob = nullptr;
    Knob* mixKnob = nullptr;
    Knob* outputKnob = nullptr;

    std::vector<std::unique_ptr<Knob>> knobs;

    std::array<juce::Rectangle<int>, ShaperEngine::numStages> stagePanels;
    juce::Rectangle<int> detectPanel, bandsPanel, outputPanel;

    int lastTriggerCount = 0;
    int flash = 0;

    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleTransientAudioProcessorEditor)
};
