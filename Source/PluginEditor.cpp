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

#include "PluginEditor.h"
#include "Presets.h"

namespace
{
    const juce::Colour background { 0xff1e2226 };
    const juce::Colour panel      { 0xff2a3036 };
    const juce::Colour accent     { 0xffe8b04a };
    const juce::Colour neutral    { 0xff8fa3b3 };
    const juce::Colour textDim    { 0xff9aa4ad };

    constexpr int knobWidth = 72;
    constexpr int knobHeight = 92;
    constexpr int headerHeight = 24;

    // A function, not a static array: copying the colours at static-init time picked
    // them up before they were initialised in the plugin DLL (no rings, no headers).
    juce::Colour stageColour (int stage)
    {
        switch (stage)
        {
            case 0:  return ScopeView::attackColour;
            case 1:  return ScopeView::bodyColour;
            default: return ScopeView::tailColour;
        }
    }

    struct StageKnobSpec
    {
        const char* what;
        const char* caption;
        const char* tooltip;
    };

    // Gain to Width, after the Time knob.
    const StageKnobSpec stageKnobSpecs[] = {
        { "gain",   "Gain",   "Level during this stage. Raise Attack for punch, lower Tail to tighten." },
        { "drive",  "Drive",  "Saturation during this stage. The type is set under Output." },
        { "tone",   "Tone",   "Tilts the sound bright (+) or dark (-) around 1 kHz during this stage." },
        { "cutoff", "Cutoff", "Low-pass filter during this stage. All the way up is Off." },
        { "width",  "Width",  "Stereo width during this stage: 0% is mono, 100% unchanged, 200% extra wide." },
    };
}

//==============================================================================
SimpleTransientAudioProcessorEditor::SimpleTransientAudioProcessorEditor (SimpleTransientAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), scope (p)
{
    addAndMakeVisible (scope);

    freezeButton.setClickingTogglesState (true);
    freezeButton.setTooltip ("Captures the last two seconds of input and keeps re-running it through "
                             "the current settings, so every knob change shows on the same hits. "
                             "Wheel to zoom, drag to pan, double-click to fit, hover for a readout.");
    freezeButton.setColour (juce::TextButton::buttonOnColourId, accent);
    freezeButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    freezeButton.onClick = [this] { scope.setFrozen (freezeButton.getToggleState()); };
    scope.onFreezeChanged = [this] (bool frozen)
    {
        freezeButton.setToggleState (frozen, juce::dontSendNotification);
    };
    addAndMakeVisible (freezeButton);

    // ---------------------------------------------------------------- presets
    for (int i = 0; i < Presets::count(); ++i)
        presetBox.addItem (Presets::name (i), i + 1);

    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.setTooltip ("Factory presets. Choosing one sets every control.");
    presetBox.onChange = [this]
    {
        if (presetBox.getSelectedId() > 0)
            processor.setCurrentProgram (presetBox.getSelectedId() - 1);
    };
    addAndMakeVisible (presetBox);

    status.setColour (juce::Label::textColourId, textDim);
    status.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (status);

    // ---------------------------------------------------------------- stages
    for (int s = 0; s < ShaperEngine::numStages; ++s)
    {
        const auto colour = stageColour (s);
        auto& row = stageKnobs[(size_t) s];

        if (s == ShaperEngine::attack)
            row[0] = &addKnob ("attack_time", "Time", colour,
                               "How long Attack lasts from the start of each hit.");
        else if (s == ShaperEngine::body)
            row[0] = &addKnob ("body_time", "Time", colour,
                               "How long Body lasts after Attack. Tail follows until the next hit.");

        for (int k = 0; k < 5; ++k)
        {
            const auto& spec = stageKnobSpecs[k];
            row[(size_t) k + 1] = &addKnob (SimpleTransientAudioProcessor::stageParamId (s, spec.what),
                                            spec.caption, colour, spec.tooltip);
        }
    }

    tailTimeNote.setText ("runs until\nthe next hit", juce::dontSendNotification);
    tailTimeNote.setFont (juce::FontOptions (12.0f));
    tailTimeNote.setJustificationType (juce::Justification::centred);
    tailTimeNote.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (tailTimeNote);

    // ---------------------------------------------------------------- detection
    addCombo (sourceCombo, "source", "Trigger", SimpleTransientAudioProcessor::getSourceNames(),
              "Where hits come from. Audio finds them in the track itself. Sidechain finds them in "
              "the sidechain input (falls back to the track when none is connected). MIDI starts a "
              "hit on every note sent to the plugin.");
    addCombo (lookaheadCombo, "lookahead", "Lookahead", SimpleTransientAudioProcessor::getLookaheadNames(),
              "Delays the audio so Attack starts just before the hit, catching its very first "
              "milliseconds. Adds that much latency, which hosts compensate.");

    sensitivityKnob = &addKnob ("sensitivity", "Sensitivity", neutral,
                                "How small a jump in level counts as a hit. Works the same for loud "
                                "and quiet material. Watch the ticks in the display.");
    retriggerKnob = &addKnob ("retrigger", "Retrigger", neutral,
                              "The shortest time between two hits. Raise it if flams or rattles "
                              "start the stages twice.");
    smoothKnob = &addKnob ("smooth", "Smooth", neutral,
                           "How gradually each stage hands over to the next. 0% switches hard, "
                           "100% fades over the whole stage.");

    // ---------------------------------------------------------------- bands
    bandsButton.setTooltip ("Splits the audio into low, mid and high. Each band finds its own hits "
                            "and applies the stage gains by its own amount. The colour still follows "
                            "the whole signal.");
    addAndMakeVisible (bandsButton);
    bandsAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "multiband", bandsButton);

    bandKnobs[0] = &addKnob ("xover_low", "Low / Mid", neutral, "Crossover between the low and mid bands.");
    bandKnobs[1] = &addKnob ("xover_high", "Mid / High", neutral, "Crossover between the mid and high bands.");
    bandKnobs[2] = &addKnob ("amt_low", "Low", neutral, "How much of the stage gains the low band gets. "
                                                         "0% leaves it alone, 200% doubles them.");
    bandKnobs[3] = &addKnob ("amt_mid", "Mid", neutral, "How much of the stage gains the mid band gets.");
    bandKnobs[4] = &addKnob ("amt_high", "High", neutral, "How much of the stage gains the high band gets.");

    // ---------------------------------------------------------------- output
    addCombo (satCombo, "sat_type", "Saturation", SimpleTransientAudioProcessor::getSatTypeNames(),
              "The saturation the Drive knobs use. Soft is smooth, Tube asymmetric and warm, Hard "
              "clips, Fold wraps the peaks back for a harsher edge.");
    resonanceKnob = &addKnob ("resonance", "Resonance", neutral, "Resonance of the stage low-pass filters.");
    mixKnob = &addKnob ("mix", "Mix", neutral, "Blend of the shaped sound with the original.");
    outputKnob = &addKnob ("output", "Output", neutral, "Output level.");

    setSize (1100, 720);
    timerCallback();
    startTimerHz (30);
}

SimpleTransientAudioProcessorEditor::Knob& SimpleTransientAudioProcessorEditor::addKnob (
    const juce::String& paramId, const juce::String& caption, juce::Colour colour, const juce::String& tooltip)
{
    auto knob = std::make_unique<Knob>();

    knob->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 18);
    knob->slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    knob->slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff434c56));
    knob->slider.setColour (juce::Slider::thumbColourId, colour.brighter (0.4f));
    knob->slider.setTooltip (tooltip);
    addAndMakeVisible (knob->slider);

    knob->caption.setText (caption, juce::dontSendNotification);
    knob->caption.setJustificationType (juce::Justification::centred);
    knob->caption.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (knob->caption);

    knob->attachment = std::make_unique<SliderAttachment> (processor.apvts, paramId, knob->slider);

    // Double-click returns to the default.
    if (auto* param = processor.apvts.getParameter (paramId))
        knob->slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));

    knobs.push_back (std::move (knob));
    return *knobs.back();
}

void SimpleTransientAudioProcessorEditor::addCombo (Combo& combo, const juce::String& paramId,
                                                    const juce::String& caption,
                                                    const juce::StringArray& items, const juce::String& tooltip)
{
    combo.box.addItemList (items, 1);
    combo.box.setTooltip (tooltip);
    addAndMakeVisible (combo.box);

    combo.caption.setText (caption, juce::dontSendNotification);
    combo.caption.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (combo.caption);

    combo.attachment = std::make_unique<ComboAttachment> (processor.apvts, paramId, combo.box);
}

void SimpleTransientAudioProcessorEditor::placeKnob (Knob& knob, juce::Rectangle<int> area)
{
    knob.caption.setBounds (area.removeFromTop (16));
    knob.slider.setBounds (area);
}

void SimpleTransientAudioProcessorEditor::placeCombo (Combo& combo, juce::Rectangle<int> area)
{
    combo.caption.setBounds (area.removeFromTop (18));
    combo.box.setBounds (area.removeFromTop (24));
}

//==============================================================================
void SimpleTransientAudioProcessorEditor::timerCallback()
{
    scope.update();

    const auto count = processor.getEngine().getTriggerCount();

    if (count != lastTriggerCount)
    {
        lastTriggerCount = count;
        flash = 4;
    }
    else if (flash > 0)
    {
        --flash;
    }

    juce::String text;
    const auto source = (int) processor.apvts.getRawParameterValue ("source")->load();

    if (source == SimpleTransientAudioProcessor::sourceSidechain && ! processor.isSidechainActive())
        text = "No sidechain connected: using the track   ";
    else if (source == SimpleTransientAudioProcessor::sourceMidi)
        text = "Hits from MIDI notes   ";

    text << (flash > 0 ? juce::String::fromUTF8 ("\xe2\x97\x8f hit") : juce::String::fromUTF8 ("\xe2\x97\x8b hit"));
    status.setText (text, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, flash > 0 ? accent : textDim);

    // A preset chosen from the host's own menu shows here too.
    if (presetBox.getSelectedId() != processor.getCurrentProgram() + 1)
        presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
}

void SimpleTransientAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("Simple Transient", 16, 10, 200, 24, juce::Justification::centredLeft);

    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title, juce::Colour colour)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);

        auto header = r.removeFromTop (headerHeight).reduced (10, 0);
        g.setColour (colour);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (title, header, juce::Justification::centredLeft);
    };

    for (int s = 0; s < ShaperEngine::numStages; ++s)
        drawPanel (stagePanels[(size_t) s], juce::String (SimpleTransientAudioProcessor::stageNames[s]).toUpperCase(),
                   stageColour (s));

    drawPanel (detectPanel, "DETECTION", neutral);
    drawPanel (bandsPanel, "BANDS", neutral);
    drawPanel (outputPanel, "OUTPUT", neutral);
}

void SimpleTransientAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    auto header = area.removeFromTop (28);
    header.removeFromLeft (190);
    presetBox.setBounds (header.removeFromLeft (200).reduced (0, 2));
    header.removeFromLeft (10);
    freezeButton.setBounds (header.removeFromLeft (80).reduced (0, 2));
    status.setBounds (header);

    area.removeFromTop (8);
    scope.setBounds (area.removeFromTop (270));
    area.removeFromTop (10);

    constexpr int gap = 10;
    const auto stagePanelWidth = 3 * knobWidth + 16;
    const auto leftWidth = 3 * stagePanelWidth + 2 * gap;

    // ---------------------------------------------------------------- stage row
    auto upper = area.removeFromTop (headerHeight + 2 * knobHeight + 12);
    auto left = upper.removeFromLeft (leftWidth);
    upper.removeFromLeft (gap);
    detectPanel = upper;

    for (int s = 0; s < ShaperEngine::numStages; ++s)
    {
        auto r = left.removeFromLeft (stagePanelWidth);
        left.removeFromLeft (gap);
        stagePanels[(size_t) s] = r;

        auto inner = r.reduced (8, 0);
        inner.removeFromTop (headerHeight);

        for (int k = 0; k < knobsPerStage; ++k)
        {
            const auto cell = juce::Rectangle<int> (inner.getX() + (k % 3) * knobWidth,
                                                    inner.getY() + (k / 3) * knobHeight,
                                                    knobWidth, knobHeight);

            if (auto* knob = stageKnobs[(size_t) s][(size_t) k])
                placeKnob (*knob, cell);
            else
                tailTimeNote.setBounds (cell.withTrimmedTop (16).withHeight (56));
        }
    }

    {
        auto inner = detectPanel.reduced (10, 0);
        inner.removeFromTop (headerHeight);

        auto combos = inner.removeFromTop (46);
        placeCombo (sourceCombo, combos.removeFromLeft (combos.getWidth() / 2).reduced (2, 0));
        placeCombo (lookaheadCombo, combos.reduced (2, 0));

        inner.removeFromTop (8);
        auto knobRow = inner.removeFromTop (knobHeight);
        const auto w = knobRow.getWidth() / 3;
        placeKnob (*sensitivityKnob, knobRow.removeFromLeft (w));
        placeKnob (*retriggerKnob, knobRow.removeFromLeft (w));
        placeKnob (*smoothKnob, knobRow);
    }

    // ---------------------------------------------------------------- lower row
    area.removeFromTop (gap);
    auto lower = area;
    bandsPanel = lower.removeFromLeft (leftWidth);
    lower.removeFromLeft (gap);
    outputPanel = lower;

    {
        auto inner = bandsPanel.reduced (10, 0);
        inner.removeFromTop (headerHeight);
        bandsButton.setBounds (inner.removeFromLeft (90).withSizeKeepingCentre (90, 24));

        for (auto* knob : bandKnobs)
            placeKnob (*knob, inner.removeFromLeft (knobWidth + 16).withHeight (knobHeight));
    }

    {
        auto inner = outputPanel.reduced (10, 0);
        inner.removeFromTop (headerHeight);
        placeCombo (satCombo, inner.removeFromLeft (100).withSizeKeepingCentre (96, 46));

        const auto w = inner.getWidth() / 3;
        placeKnob (*resonanceKnob, inner.removeFromLeft (w).withHeight (knobHeight));
        placeKnob (*mixKnob, inner.removeFromLeft (w).withHeight (knobHeight));
        placeKnob (*outputKnob, inner.withHeight (knobHeight));
    }
}
