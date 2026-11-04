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

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

const char* const SimpleTransientAudioProcessor::stageIds[]   = { "atk", "body", "tail" };
const char* const SimpleTransientAudioProcessor::stageNames[] = { "Attack", "Body", "Tail" };
const char* const SimpleTransientAudioProcessor::bandIds[]    = { "low", "mid", "high" };

namespace
{
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::String signedDb (float v, int)
    {
        return (v > 0.04f ? "+" : "") + juce::String (v, 1) + " dB";
    }

    juce::String plainDb (float v, int)       { return juce::String (v, 1) + " dB"; }
    juce::String percent (float v, int)       { return juce::String (juce::roundToInt (v)) + "%"; }

    juce::String milliseconds (float v, int)
    {
        return v < 10.0f ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms";
    }

    juce::String hertz (float v, int)
    {
        return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz"
                           : juce::String (v / 1000.0f, v < 10000.0f ? 2 : 1) + " kHz";
    }

    juce::String cutoff (float v, int max)
    {
        return v >= 19950.0f ? juce::String ("Off") : hertz (v, max);
    }

    /** A range whose centre sits at `centre`, for times and frequencies. */
    juce::NormalisableRange<float> skewed (float lo, float hi, float centre, float step = 0.0f)
    {
        juce::NormalisableRange<float> r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    }

    std::unique_ptr<juce::AudioParameterFloat> floatParam (const juce::String& id, const juce::String& name,
                                                           juce::NormalisableRange<float> range, float def,
                                                           juce::String (*text) (float, int))
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def,
                                                            Attributes().withStringFromValueFunction (text));
    }
}

//==============================================================================
juce::String SimpleTransientAudioProcessor::stageParamId (int stage, const char* what)
{
    return juce::String (stageIds[stage]) + "_" + what;
}

double SimpleTransientAudioProcessor::lookaheadMs (int index) noexcept
{
    static constexpr double ms[] = { 0.0, 1.0, 2.0, 5.0 };
    return ms[juce::jlimit (0, 3, index)];
}

juce::AudioProcessorValueTreeState::ParameterLayout SimpleTransientAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // ---------------------------------------------------------------- the stages
    for (int s = 0; s < ShaperEngine::numStages; ++s)
    {
        const juce::String name (stageNames[s]);
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> (stageIds[s], name, " | ");

        group->addChild (floatParam (stageParamId (s, "gain"), name + " Gain",
                                     { -24.0f, 24.0f, 0.1f }, 0.0f, signedDb));
        group->addChild (floatParam (stageParamId (s, "drive"), name + " Drive",
                                     { 0.0f, 24.0f, 0.1f }, 0.0f, plainDb));
        group->addChild (floatParam (stageParamId (s, "tone"), name + " Tone",
                                     { -12.0f, 12.0f, 0.1f }, 0.0f, signedDb));
        group->addChild (floatParam (stageParamId (s, "cutoff"), name + " Cutoff",
                                     skewed (20.0f, 20000.0f, 1000.0f), 20000.0f, cutoff));
        group->addChild (floatParam (stageParamId (s, "width"), name + " Width",
                                     { 0.0f, 200.0f, 1.0f }, 100.0f, percent));
        layout.add (std::move (group));
    }

    // ---------------------------------------------------------------- timing
    layout.add (floatParam ("attack_time", "Attack Time", skewed (1.0f, 200.0f, 20.0f), 15.0f, milliseconds));
    layout.add (floatParam ("body_time", "Body Time", skewed (10.0f, 2000.0f, 200.0f), 150.0f, milliseconds));
    layout.add (floatParam ("smooth", "Smooth", { 0.0f, 100.0f, 1.0f }, 50.0f, percent));

    // ---------------------------------------------------------------- detection
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "source", 1 }, "Source",
                                                              getSourceNames(), sourceAudio));
    layout.add (floatParam ("sensitivity", "Sensitivity", { 0.0f, 100.0f, 1.0f }, 50.0f, percent));
    layout.add (floatParam ("retrigger", "Retrigger", skewed (5.0f, 500.0f, 60.0f), 40.0f, milliseconds));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lookahead", 1 }, "Lookahead",
                                                              getLookaheadNames(), 0));

    // ---------------------------------------------------------------- bands
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "multiband", 1 }, "Bands", false));
    layout.add (floatParam ("xover_low", "Low Crossover", skewed (40.0f, 1000.0f, 200.0f), 150.0f, hertz));
    layout.add (floatParam ("xover_high", "High Crossover", skewed (1000.0f, 12000.0f, 3000.0f), 2500.0f, hertz));

    const char* bandNames[] = { "Low Amount", "Mid Amount", "High Amount" };

    for (int b = 0; b < ShaperEngine::numBands; ++b)
        layout.add (floatParam (juce::String ("amt_") + bandIds[b], bandNames[b],
                                { 0.0f, 200.0f, 1.0f }, 100.0f, percent));

    // ---------------------------------------------------------------- colour, output
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "sat_type", 1 }, "Saturation",
                                                              getSatTypeNames(), ColorChain::soft));
    layout.add (floatParam ("resonance", "Resonance", { 0.0f, 100.0f, 1.0f }, 0.0f, percent));
    layout.add (floatParam ("mix", "Mix", { 0.0f, 100.0f, 1.0f }, 100.0f, percent));
    layout.add (floatParam ("output", "Output", { -24.0f, 24.0f, 0.1f }, 0.0f, signedDb));

    return layout;
}

//==============================================================================
SimpleTransientAudioProcessor::SimpleTransientAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (int s = 0; s < ShaperEngine::numStages; ++s)
    {
        auto& p = stageParams[(size_t) s];
        p.gain   = apvts.getRawParameterValue (stageParamId (s, "gain"));
        p.drive  = apvts.getRawParameterValue (stageParamId (s, "drive"));
        p.tone   = apvts.getRawParameterValue (stageParamId (s, "tone"));
        p.cutoff = apvts.getRawParameterValue (stageParamId (s, "cutoff"));
        p.width  = apvts.getRawParameterValue (stageParamId (s, "width"));
    }

    for (int b = 0; b < ShaperEngine::numBands; ++b)
        bandAmountParams[(size_t) b] = apvts.getRawParameterValue (juce::String ("amt_") + bandIds[b]);

    attackTimeParam  = apvts.getRawParameterValue ("attack_time");
    bodyTimeParam    = apvts.getRawParameterValue ("body_time");
    smoothParam      = apvts.getRawParameterValue ("smooth");
    sourceParam      = apvts.getRawParameterValue ("source");
    sensitivityParam = apvts.getRawParameterValue ("sensitivity");
    retriggerParam   = apvts.getRawParameterValue ("retrigger");
    lookaheadParam   = apvts.getRawParameterValue ("lookahead");
    multibandParam   = apvts.getRawParameterValue ("multiband");
    xoverLowParam    = apvts.getRawParameterValue ("xover_low");
    xoverHighParam   = apvts.getRawParameterValue ("xover_high");
    satTypeParam     = apvts.getRawParameterValue ("sat_type");
    resonanceParam   = apvts.getRawParameterValue ("resonance");
    mixParam         = apvts.getRawParameterValue ("mix");
    outputParam      = apvts.getRawParameterValue ("output");
}

SimpleTransientAudioProcessor::~SimpleTransientAudioProcessor()
{
    cancelPendingUpdate();
}

//==============================================================================
bool SimpleTransientAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto main = layouts.getMainOutputChannelSet();

    if (main != juce::AudioChannelSet::mono() && main != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainInputChannelSet() != main)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto side = layouts.getChannelSet (true, 1);

        if (! side.isDisabled() && side != juce::AudioChannelSet::mono()
                                && side != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void SimpleTransientAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock, getMainBusNumInputChannels());

    {
        const juce::ScopedLock lock (captureLock);
        const auto capacity = (int) std::ceil (captureSeconds * sampleRate);
        captureMain.setSize (2, capacity);
        captureSide.setSize (2, capacity);
        captureMain.clear();
        captureSide.clear();
        captureNotes.assign ((size_t) capacity, 0);
        captureWrite = 0;
        captureFilled = 0;
        captureHadSide = false;
    }

    const auto la = (int) std::round (lookaheadMs ((int) lookaheadParam->load()) * 0.001 * sampleRate);
    engine.setLookahead (la);
    engineLookahead.store (engine.getLookahead());
    setLatencySamples (engine.getLookahead());
}

void SimpleTransientAudioProcessor::reset()
{
    engine.reset();
}

ShaperEngine::Settings SimpleTransientAudioProcessor::readSettings() const
{
    ShaperEngine::Settings s;

    for (size_t i = 0; i < (size_t) ShaperEngine::numStages; ++i)
    {
        auto& st = s.stages[i];
        const auto& p = stageParams[i];
        st.gainDb   = p.gain->load();
        st.driveDb  = p.drive->load();
        st.toneDb   = p.tone->load();
        st.cutoffHz = p.cutoff->load();
        st.width    = p.width->load() * 0.01f;
    }

    s.attackMs = attackTimeParam->load();
    s.bodyMs = bodyTimeParam->load();
    s.smooth = smoothParam->load() * 0.01f;

    s.sensitivity = sensitivityParam->load() * 0.01f;
    s.retriggerMs = retriggerParam->load();

    s.multiband = multibandParam->load() > 0.5f;
    s.crossoverLowHz = xoverLowParam->load();
    s.crossoverHighHz = xoverHighParam->load();

    for (size_t b = 0; b < (size_t) ShaperEngine::numBands; ++b)
        s.bandAmount[b] = bandAmountParams[b]->load() * 0.01f;

    s.satType = (int) satTypeParam->load();
    s.resonance = resonanceParam->load() * 0.01f;
    s.mix = mixParam->load() * 0.01f;
    s.outputDb = outputParam->load();

    return s;
}

void SimpleTransientAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // ------------------------------------------------------------ lookahead
    const auto wantedLookahead = (int) std::round (lookaheadMs ((int) lookaheadParam->load())
                                                   * 0.001 * currentSampleRate);

    if (wantedLookahead != engine.getLookahead())
    {
        engine.setLookahead (wantedLookahead);
        engineLookahead.store (engine.getLookahead());
        triggerAsyncUpdate();   // tell the host on the message thread
    }

    // ------------------------------------------------------------ buses
    auto main = getBusBuffer (buffer, true, 0);

    const auto* sideBus = getBus (true, 1);
    const auto sideOn = sideBus != nullptr && sideBus->isEnabled() && sideBus->getNumberOfChannels() > 0;
    sidechainActive.store (sideOn);

    juce::AudioBuffer<float> side;   // a view: refers to the host's channels, owns nothing

    if (sideOn)
        side = getBusBuffer (buffer, true, 1);

    // ------------------------------------------------------------ triggers
    // Note-ons are gathered whatever the source: the capture keeps them, so a frozen
    // preview can be switched to MIDI after the fact.
    const auto source = (int) sourceParam->load();
    int numTriggers = 0;

    {
        for (const auto metadata : midi)
        {
            const auto msg = metadata.getMessage();

            if (msg.isNoteOn() && numTriggers < maxTriggersPerBlock)
                triggers[(size_t) numTriggers++] = juce::jlimit (0, main.getNumSamples() - 1,
                                                                 metadata.samplePosition);
        }
    }

    midi.clear();

    // A Sidechain source with nothing connected falls back to the input, rather than
    // going silent and looking broken.
    const juce::AudioBuffer<float>* detector = nullptr;

    if (source == sourceAudio || (source == sourceSidechain && ! sideOn))
        detector = &main;
    else if (source == sourceSidechain)
        detector = &side;

    writeCapture (main, sideOn ? &side : nullptr, numTriggers);

    engine.process (main, detector, triggers.data(), source == sourceMidi ? numTriggers : 0, readSettings());

    // Nothing comes out of a sidechain bus, but some hosts share the buffer.
    for (int ch = main.getNumChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

void SimpleTransientAudioProcessor::handleAsyncUpdate()
{
    setLatencySamples (engineLookahead.load());
}

//==============================================================================
void SimpleTransientAudioProcessor::writeCapture (const juce::AudioBuffer<float>& main,
                                                  const juce::AudioBuffer<float>* side, int numNotes) noexcept
{
    // Held: write nothing, and say so, so the UI knows the ring is stable to copy.
    if (captureHold.load (std::memory_order_acquire))
    {
        captureHeld.store (true, std::memory_order_release);
        return;
    }

    captureHeld.store (false, std::memory_order_release);

    const auto capacity = captureNotes.size();

    if (capacity == 0 || main.getNumChannels() == 0)
        return;

    const auto n = main.getNumSamples();
    const auto start = captureWrite;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto* in = main.getReadPointer (juce::jmin (ch, main.getNumChannels() - 1));
        const auto* sc = side != nullptr ? side->getReadPointer (juce::jmin (ch, side->getNumChannels() - 1)) : nullptr;
        auto* ringMain = captureMain.getWritePointer (ch);
        auto* ringSide = captureSide.getWritePointer (ch);
        auto w = start;

        for (int i = 0; i < n; ++i)
        {
            ringMain[w] = in[i];
            ringSide[w] = sc != nullptr ? sc[i] : 0.0f;

            if (++w >= (int) capacity)
                w = 0;
        }
    }

    for (int i = 0; i < n; ++i)
        captureNotes[(size_t) ((start + i) % (int) capacity)] = 0;

    for (int t = 0; t < numNotes; ++t)
        captureNotes[(size_t) ((start + triggers[(size_t) t]) % (int) capacity)] = 1;

    captureWrite = (start + n) % (int) capacity;
    captureFilled = juce::jmin ((int) capacity, captureFilled + n);
    captureHadSide = captureHadSide || side != nullptr;
}

void SimpleTransientAudioProcessor::setCaptureHold (bool hold) noexcept
{
    captureHold.store (hold, std::memory_order_release);
}

bool SimpleTransientAudioProcessor::copyCapture (Capture& dest, bool force)
{
    if (! force && (! captureHold.load() || ! captureHeld.load (std::memory_order_acquire)))
        return false;

    const juce::ScopedLock lock (captureLock);

    const auto capacity = (int) captureNotes.size();
    const auto length = captureFilled;

    if (length == 0)
        return false;

    dest.sampleRate = currentSampleRate;
    dest.hadSidechain = captureHadSide;
    dest.main.setSize (2, length);
    dest.side.setSize (2, length);
    dest.notes.assign ((size_t) length, 0);

    const auto oldest = (captureWrite - length + capacity) % capacity;

    for (int i = 0; i < length; ++i)
    {
        const auto r = (oldest + i) % capacity;

        for (int ch = 0; ch < 2; ++ch)
        {
            dest.main.setSample (ch, i, captureMain.getSample (ch, r));
            dest.side.setSample (ch, i, captureSide.getSample (ch, r));
        }

        dest.notes[(size_t) i] = captureNotes[(size_t) r];
    }

    return true;
}

//==============================================================================
int SimpleTransientAudioProcessor::getNumPrograms()
{
    return Presets::count();
}

void SimpleTransientAudioProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, Presets::count()))
        return;

    currentPreset = index;
    Presets::apply (apvts, index);

    // Without this, a preset picked in the plugin's own menu leaves the host's preset
    // field showing the previous one (seen in Cubase).
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

const juce::String SimpleTransientAudioProcessor::getProgramName (int index)
{
    return Presets::name (index);
}

//==============================================================================
juce::AudioProcessorEditor* SimpleTransientAudioProcessor::createEditor()
{
    return new SimpleTransientAudioProcessorEditor (*this);
}

void SimpleTransientAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("preset", currentPreset, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SimpleTransientAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            currentPreset = juce::jlimit (0, Presets::count() - 1, (int) state.getProperty ("preset", 0));
            apvts.replaceState (state);
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SimpleTransientAudioProcessor();
}
