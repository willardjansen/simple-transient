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

/*
    Headless harness: drives the engine directly, and the processor for parameters,
    presets, MIDI and state. Run the TransientTest target; exit code 0 == pass.

    Unless a test says otherwise: 48 kHz, and "hits" are decaying 180 Hz bursts with an
    instant onset, like a synthetic tom.
*/

#include "../Source/ColorChain.h"
#include "../Source/FrozenPreview.h"
#include "../Source/PluginProcessor.h"
#include "../Source/Presets.h"
#include "../Source/ScopeView.h"
#include "../Source/ShaperEngine.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <cmath>
#include <iostream>
#include <vector>

//==============================================================================
namespace
{

constexpr double sr = 48000.0;
constexpr int ms = 48;   // samples per millisecond

int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  [ok]   " : "  [FAIL] ") << what << std::endl;

    if (! condition)
        ++failures;
}

void section (const char* name)
{
    std::cout << std::endl << name << std::endl;
}

using Signal = std::array<std::vector<float>, 2>;

Signal silence (int length)
{
    Signal s;
    for (auto& c : s)
        c.assign ((size_t) length, 0.0f);
    return s;
}

Signal noise (int length, float level, int seed = 1)
{
    auto s = silence (length);
    juce::Random random (seed);

    for (auto& c : s)
        for (auto& x : c)
            x = level * (random.nextFloat() * 2.0f - 1.0f);

    return s;
}

Signal sine (int length, double hz, float level)
{
    auto s = silence (length);

    for (int i = 0; i < length; ++i)
        s[0][(size_t) i] = s[1][(size_t) i] = level * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / sr);

    return s;
}

/** Adds a decaying burst at each position, at the given level. */
void addHits (Signal& s, const std::vector<int>& positions, const std::vector<float>& levels,
              double decayMs = 60.0)
{
    for (size_t h = 0; h < positions.size(); ++h)
    {
        const auto level = levels[h % levels.size()];

        for (int i = 0; positions[h] + i < (int) s[0].size(); ++i)
        {
            const auto env = std::exp (-i / (decayMs * 0.001 * sr));
            const auto x = level * (float) (env * std::sin (2.0 * juce::MathConstants<double>::pi * 180.0 * i / sr));
            s[0][(size_t) (positions[h] + i)] += x;
            s[1][(size_t) (positions[h] + i)] += x;
        }
    }
}

juce::AudioBuffer<float> toBuffer (const Signal& s, int start, int length)
{
    juce::AudioBuffer<float> b (2, length);

    for (int ch = 0; ch < 2; ++ch)
        b.copyFrom (ch, 0, s[(size_t) ch].data() + start, length);

    return b;
}

enum class Detect { input, sidechain, none };

/** Runs a whole signal through an engine in blocks. Block sizes cycle through `blocks`. */
Signal run (ShaperEngine& engine, const Signal& input, const ShaperEngine::Settings& settings,
            std::vector<int> blocks = { 512 }, Detect detect = Detect::input,
            const Signal* sidechain = nullptr, const std::vector<int>& midi = {})
{
    auto output = input;
    const auto length = (int) input[0].size();
    size_t blockIndex = 0;

    for (int pos = 0; pos < length;)
    {
        const auto n = std::min (blocks[blockIndex++ % blocks.size()], length - pos);
        auto buffer = toBuffer (input, pos, n);

        juce::AudioBuffer<float> side;
        const juce::AudioBuffer<float>* detector = nullptr;

        if (detect == Detect::input)
        {
            detector = &buffer;
        }
        else if (detect == Detect::sidechain)
        {
            side = toBuffer (*sidechain, pos, n);
            detector = &side;
        }

        std::vector<int> triggers;
        for (auto t : midi)
            if (t >= pos && t < pos + n)
                triggers.push_back (t - pos);

        engine.process (buffer, detector, triggers.data(), (int) triggers.size(), settings);

        for (int ch = 0; ch < 2; ++ch)
            std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + n,
                       output[(size_t) ch].begin() + pos);

        pos += n;
    }

    return output;
}

void setup (ShaperEngine& e, int lookahead = 0)
{
    e.prepare (sr, 512, 2);
    e.setLookahead (lookahead);
    e.reset();
}

float rms (const std::vector<float>& x, int start, int length)
{
    double sum = 0.0;
    for (int i = start; i < start + length; ++i)
        sum += (double) x[(size_t) i] * x[(size_t) i];
    return (float) std::sqrt (sum / length);
}

/** Output level relative to input over a window, in dB. */
float gainDb (const Signal& in, const Signal& out, int start, int length, int delay = 0)
{
    return juce::Decibels::gainToDecibels (rms (out[0], start + delay, length) / rms (in[0], start, length));
}

float maxDifference (const Signal& a, const Signal& b, int delay = 0)
{
    float worst = 0.0f;

    for (size_t ch = 0; ch < 2; ++ch)
        for (size_t i = (size_t) delay; i < a[ch].size(); ++i)
            worst = std::max (worst, std::abs (b[ch][i] - a[ch][i - (size_t) delay]));

    return worst;
}

//==============================================================================
void testNeutralIsTransparent()
{
    section ("Neutral settings pass audio through");

    auto input = noise ((int) sr, 0.3f, 7);
    addHits (input, { 4800, 20000, 31000 }, { 0.6f });

    {
        ShaperEngine engine; setup (engine);
        const auto out = run (engine, input, {});
        check (maxDifference (input, out) < 1.0e-5f, "wideband: output equals input");
        check (engine.getTriggerCount() >= 3, "and the hits were still found (" + juce::String (engine.getTriggerCount()) + ")");
    }

    {
        ShaperEngine engine; setup (engine, 96);
        const auto out = run (engine, input, {});
        check (maxDifference (input, out, 96) < 1.0e-5f, "2 ms lookahead: output is the input 96 samples later");
    }
}

void testMultibandIsFlat()
{
    section ("Bands on, neutral: every frequency comes out at its own level");

    ShaperEngine::Settings s;
    s.multiband = true;

    for (auto hz : { 50.0, 150.0, 600.0, 2500.0, 9000.0 })
    {
        ShaperEngine engine; setup (engine);
        const auto input = sine ((int) sr / 2, hz, 0.25f);
        const auto out = run (engine, input, s);
        const auto g = gainDb (input, out, (int) sr / 4, (int) sr / 4);
        check (std::abs (g) < 0.1f, juce::String (hz) + " Hz: " + juce::String (g, 3) + " dB");
    }
}

void testHitsAtAnyLevel()
{
    section ("Hits are found whatever their level");

    std::vector<int> hits;
    for (int i = 0; i < 8; ++i)
        hits.push_back (2400 + i * 250 * ms);

    auto input = silence ((int) (2.2 * sr));
    // -3 dBFS and -40 dBFS, alternating. Short decays, so each loud hit has died away
    // before the quiet one (a 60 ms decay would leave it as loud as the quiet hit).
    addHits (input, hits, { 0.7f, 0.01f }, 25.0);

    ShaperEngine engine; setup (engine);
    run (engine, input, {});
    check (engine.getTriggerCount() == (int) hits.size(),
           juce::String (engine.getTriggerCount()) + " triggers for " + juce::String ((int) hits.size()) + " hits");
}

void testSteadyMaterialDoesNotTrigger()
{
    section ("Steady material doesn't look like hits");

    struct Case { const char* name; Signal signal; };
    Case cases[] = {
        { "50 Hz sine", sine ((int) sr, 50.0, 0.5f) },
        { "1 kHz sine", sine ((int) sr, 1000.0, 0.5f) },
        { "white noise", noise ((int) sr, 0.5f, 3) },
    };

    for (auto& c : cases)
    {
        ShaperEngine engine; setup (engine);
        run (engine, c.signal, {});
        // The start of the signal is itself a hit.
        check (engine.getTriggerCount() <= 1, juce::String (c.name) + ": " + juce::String (engine.getTriggerCount()) + " trigger(s)");
    }

    {
        // A noise bed that steps up 12 dB halfway is a hit, and only one.
        auto input = noise ((int) sr, 0.05f, 4);
        for (auto& c : input)
            for (size_t i = (size_t) sr / 2; i < c.size(); ++i)
                c[i] *= 4.0f;

        ShaperEngine engine; setup (engine);
        run (engine, input, {});
        check (engine.getTriggerCount() == 2, "noise stepping up 12 dB: start + step = "
                                                  + juce::String (engine.getTriggerCount()));
    }
}

void testStagesOverTime()
{
    section ("Each stage applies its own gain, in order");

    ShaperEngine::Settings s;
    s.smooth = 0.0f;
    s.attackMs = 20.0f;
    s.bodyMs = 100.0f;
    s.stages[0].gainDb = 12.0f;
    s.stages[1].gainDb = -6.0f;
    s.stages[2].gainDb = 3.0f;

    // A steady tone with a hit on top: the tone carries the gain we measure.
    auto input = sine ((int) sr, 1000.0, 0.05f);
    const auto hit = 12000;
    addHits (input, { hit }, { 0.8f }, 30.0);

    ShaperEngine engine; setup (engine);
    const auto out = run (engine, input, s);

    check (std::abs (gainDb (input, out, 6000, 4800) - 3.0f) < 0.3f,
           "before the hit (Tail): " + juce::String (gainDb (input, out, 6000, 4800), 2) + " dB");
    check (std::abs (gainDb (input, out, hit + 4 * ms, 12 * ms) - 12.0f) < 0.5f,
           "Attack: " + juce::String (gainDb (input, out, hit + 4 * ms, 12 * ms), 2) + " dB");
    check (std::abs (gainDb (input, out, hit + 40 * ms, 60 * ms) + 6.0f) < 0.5f,
           "Body: " + juce::String (gainDb (input, out, hit + 40 * ms, 60 * ms), 2) + " dB");
    check (std::abs (gainDb (input, out, hit + 200 * ms, 100 * ms) - 3.0f) < 0.5f,
           "Tail again: " + juce::String (gainDb (input, out, hit + 200 * ms, 100 * ms), 2) + " dB");
}

void testMidiTriggers()
{
    section ("MIDI notes start the stages exactly where they are");

    ShaperEngine::Settings s;
    s.smooth = 0.0f;
    s.attackMs = 50.0f;
    s.stages[0].gainDb = 12.0f;

    const auto input = sine ((int) sr / 2, 1000.0, 0.1f);
    const auto note = 4801;

    ShaperEngine engine; setup (engine);
    const auto out = run (engine, input, s, { 512 }, Detect::none, nullptr, { note });

    check (engine.getTriggerCount() == 1, "one trigger for one note");
    check (std::abs (out[0][note - 1] - input[0][note - 1]) < 1.0e-6f, "the sample before the note is untouched");
    check (std::abs (gainDb (input, out, note + 2 * ms, 40 * ms) - 12.0f) < 0.2f,
           "Attack after the note: " + juce::String (gainDb (input, out, note + 2 * ms, 40 * ms), 2) + " dB");
}

void testLookaheadLeadsTheHit()
{
    section ("Lookahead starts Attack before the hit");

    ShaperEngine::Settings s;
    s.smooth = 0.0f;
    s.stages[0].gainDb = 12.0f;

    auto input = silence ((int) sr / 2);
    const auto hit = 9600;
    addHits (input, { hit }, { 0.5f });

    auto measure = [&] (int lookahead)
    {
        ShaperEngine engine; setup (engine, lookahead);
        const auto out = run (engine, input, s);
        // The first half-millisecond of the hit as it comes out.
        return gainDb (input, out, hit, ms / 2, lookahead);
    };

    const auto without = measure (0);
    const auto with = measure (96);
    check (without < with - 2.0f, "without: the first 0.5 ms gets " + juce::String (without, 1) + " dB");
    check (with > 11.0f, "with 2 ms: the first 0.5 ms gets " + juce::String (with, 1) + " dB");
}

void testRetrigger()
{
    section ("Retrigger time keeps a flam to one hit");

    auto input = silence ((int) sr / 2);
    addHits (input, { 4800, 4800 + 10 * ms }, { 0.3f, 0.9f });

    ShaperEngine::Settings s;

    s.retriggerMs = 40.0f;
    {
        ShaperEngine engine; setup (engine);
        run (engine, input, s);
        check (engine.getTriggerCount() == 1, "40 ms: hits 10 ms apart trigger once (" + juce::String (engine.getTriggerCount()) + ")");
    }

    s.retriggerMs = 5.0f;
    {
        ShaperEngine engine; setup (engine);
        run (engine, input, s);
        check (engine.getTriggerCount() == 2, "5 ms: they trigger twice (" + juce::String (engine.getTriggerCount()) + ")");
    }
}

void testSidechain()
{
    section ("A sidechain triggers the stages on the main signal");

    ShaperEngine::Settings s;
    s.smooth = 0.0f;
    s.stages[2].gainDb = -24.0f;   // duck the tail: a gate-like pump

    const auto input = sine ((int) sr, 300.0, 0.2f);
    auto side = silence ((int) sr);
    addHits (side, { 4800, 28800 }, { 0.8f });

    ShaperEngine engine; setup (engine);
    const auto out = run (engine, input, s, { 512 }, Detect::sidechain, &side);

    check (engine.getTriggerCount() == 2, "two sidechain hits, two triggers (" + juce::String (engine.getTriggerCount()) + ")");
    check (gainDb (input, out, 4800 + 3 * ms, 10 * ms) > -1.0f, "open during Attack");
    check (gainDb (input, out, 24000, 2400) < -20.0f, "ducked in the Tail");
}

void testColour()
{
    section ("Colour: drive, tone, filter and width");

    ColorChain chain;
    chain.prepare (sr);

    {
        ColorChain::Controls c;
        c.driveDb = 18.0f;
        c.satType = ColorChain::tube;

        double sum = 0.0;
        float diff = 0.0f;

        for (int i = 0; i < (int) sr; ++i)
        {
            const auto x = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 100.0 * i / sr);
            float frame[2] = { x, x };
            chain.process (frame, 2, c);

            if (i > (int) sr / 2)
            {
                sum += frame[0];
                diff = std::max (diff, std::abs (frame[0] - x));
            }
        }

        check (diff > 0.05f, "18 dB of Tube drive changes the waveform");
        check (std::abs (sum / (sr / 2)) < 1.0e-3, "and leaves no DC behind (" + juce::String (sum / (sr / 2), 6) + ")");
    }

    for (auto [toneDb, expect] : { std::pair { 6.0f, 1.0f }, std::pair { -6.0f, -1.0f } })
    {
        chain.reset();
        ColorChain::Controls c;
        c.toneDb = toneDb;

        // RMS, not peaks: at 6 samples a cycle the sampled peak depends on the phase.
        double inSum = 0.0, outSum = 0.0;

        for (int i = 0; i < (int) sr / 4; ++i)
        {
            const auto x = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 8000.0 * i / sr);
            float frame[2] = { x, x };
            chain.process (frame, 2, c);

            if (i > (int) sr / 8)
            {
                inSum += (double) x * x;
                outSum += (double) frame[0] * frame[0];
            }
        }

        const auto db = (float) (10.0 * std::log10 (outSum / inSum));
        check (db * expect > 2.5f, "Tone " + juce::String (toneDb, 0) + " dB moves 8 kHz by " + juce::String (db, 1) + " dB");
    }

    {
        chain.reset();
        ColorChain::Controls c;
        c.cutoffHz = 500.0f;

        float peak = 0.0f;

        for (int i = 0; i < (int) sr / 4; ++i)
        {
            const auto x = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 5000.0 * i / sr);
            float frame[2] = { x, x };
            chain.process (frame, 2, c);
            if (i > (int) sr / 8)
                peak = std::max (peak, std::abs (frame[0]));
        }

        check (peak < 0.5f * 0.02f, "Cutoff 500 Hz takes 5 kHz down by more than 34 dB");
    }

    {
        chain.reset();
        ColorChain::Controls c;
        c.width = 0.0f;
        float frame[2] = { 0.7f, -0.2f };
        chain.process (frame, 2, c);
        check (std::abs (frame[0] - frame[1]) < 1.0e-6f, "Width 0% is mono");
    }
}

void testBandAmounts()
{
    section ("Band amounts");

    // Amount 0 everywhere: the stage gains do nothing, whatever they are.
    ShaperEngine::Settings s;
    s.multiband = true;
    s.bandAmount = { 0.0f, 0.0f, 0.0f };
    s.stages[0].gainDb = 12.0f;
    s.stages[2].gainDb = -12.0f;

    auto input = noise ((int) sr, 0.1f, 9);
    addHits (input, { 4800, 24000 }, { 0.8f });

    ShaperEngine engine; setup (engine);
    const auto out = run (engine, input, s);
    const auto g = gainDb (input, out, (int) sr / 2, (int) sr / 2);
    check (std::abs (g) < 0.2f, "all amounts 0%: level unchanged (" + juce::String (g, 2) + " dB)");

    // Only the low band ducks its Tail: a 60 Hz tone drops, a 6 kHz tone doesn't.
    s.bandAmount = { 1.0f, 0.0f, 0.0f };
    s.stages[0].gainDb = 0.0f;

    for (auto [hz, expectDucked] : { std::pair { 60.0, true }, std::pair { 6000.0, false } })
    {
        ShaperEngine e; setup (e);
        const auto tone = sine ((int) sr, hz, 0.2f);
        const auto o = run (e, tone, s);
        const auto gd = gainDb (tone, o, (int) sr / 2, (int) sr / 2);
        check (expectDucked ? gd < -10.0f : std::abs (gd) < 0.5f,
               juce::String (hz) + " Hz with only the low band shaped: " + juce::String (gd, 2) + " dB");
    }
}

ShaperEngine::Settings busySettings()
{
    ShaperEngine::Settings s;
    s.stages[0] = { 6.0f, 9.0f, 3.0f, 12000.0f, 0.7f };
    s.stages[1] = { -2.0f, 3.0f, -1.0f, 6000.0f, 1.2f };
    s.stages[2] = { -8.0f, 0.0f, -4.0f, 2000.0f, 1.6f };
    s.multiband = true;
    s.bandAmount = { 1.3f, 1.0f, 0.6f };
    s.satType = ColorChain::tube;
    s.resonance = 0.3f;
    s.mix = 0.8f;
    return s;
}

void testBlockSizeIndependence()
{
    section ("Block size doesn't change the result");

    auto input = noise ((int) sr, 0.1f, 11);
    addHits (input, { 3000, 15000, 15500, 30000 }, { 0.8f, 0.2f });
    const auto s = busySettings();

    ShaperEngine a; setup (a, 48);
    ShaperEngine b; setup (b, 48);
    const auto big = run (a, input, s, { 1024 });
    const auto odd = run (b, input, s, { 1, 7, 64, 333, 512, 2, 999 });

    check (maxDifference (big, odd) < 1.0e-6f, "1024-sample blocks == ragged blocks");
}

void testExtremesStayFinite()
{
    section ("Extreme settings stay finite");

    ShaperEngine::Settings s;
    for (auto& st : s.stages)
        st = { 24.0f, 24.0f, 12.0f, 20.0f, 2.0f };
    s.multiband = true;
    s.bandAmount = { 2.0f, 2.0f, 2.0f };
    s.satType = ColorChain::fold;
    s.resonance = 1.0f;
    s.outputDb = 24.0f;
    s.smooth = 0.0f;
    s.attackMs = 1.0f;
    s.bodyMs = 10.0f;
    s.retriggerMs = 5.0f;

    auto input = noise ((int) sr, 1.0f, 13);
    addHits (input, { 1000, 2000, 3000 }, { 1.0f });

    ShaperEngine engine; setup (engine, 240);
    const auto out = run (engine, input, s);

    bool finite = true;
    float peak = 0.0f;

    for (auto& c : out)
        for (auto x : c)
        {
            finite = finite && std::isfinite (x);
            peak = std::max (peak, std::abs (x));
        }

    check (finite, "no NaN or infinity");
    check (peak < 1000.0f, "peak stays bounded (" + juce::String (peak, 1) + ")");
}

//==============================================================================
void prepare (SimpleTransientAudioProcessor& p, int block = 512)
{
    p.setRateAndBufferSizeDetails ((int) sr, block);
    p.prepareToPlay ((int) sr, block);
}

void setParam (SimpleTransientAudioProcessor& p, const char* id, float real)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (real));
}

void testProcessorMidi()
{
    section ("Processor: MIDI source");

    SimpleTransientAudioProcessor p;
    setParam (p, "source", (float) SimpleTransientAudioProcessor::sourceMidi);
    prepare (p);

    auto input = silence (512);
    addHits (input, { 10 }, { 0.9f });   // loud, but with MIDI as the source it mustn't count
    auto buffer = toBuffer (input, 0, 512);

    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 200);
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 300);
    p.processBlock (buffer, midi);

    check (p.getEngine().getTriggerCount() == 1, "one note-on, one trigger; the audio hit is ignored");
    check (midi.isEmpty(), "no MIDI is passed on");
}

void testProcessorLookahead()
{
    section ("Processor: lookahead is reported as latency");

    SimpleTransientAudioProcessor p;
    setParam (p, "lookahead", 2.0f);   // 2 ms
    prepare (p);
    check (p.getLatencySamples() == 96, "2 ms at 48 kHz: " + juce::String (p.getLatencySamples()) + " samples");

    setParam (p, "lookahead", 3.0f);   // 5 ms, changed while running
    auto buffer = toBuffer (silence (256), 0, 256);
    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    check (p.getEngine().getLookahead() == 240, "changed to 5 ms while playing: the engine runs 240 samples");
}

void testPresets()
{
    section ("Presets");

    SimpleTransientAudioProcessor p;
    setParam (p, "mix", 30.0f);
    p.setCurrentProgram (1);   // Punchy Drums

    check (p.getProgramName (1) == "Punchy Drums", "program 1 is Punchy Drums");
    check (std::abs (p.apvts.getRawParameterValue ("atk_gain")->load() - 6.0f) < 0.05f, "it sets Attack Gain to +6 dB");
    check (std::abs (p.apvts.getRawParameterValue ("mix")->load() - 100.0f) < 0.05f, "and puts everything else back to default");

    p.setCurrentProgram (0);
    check (std::abs (p.apvts.getRawParameterValue ("atk_gain")->load()) < 0.05f, "Init clears it again");
}

void testFrozenPreview()
{
    section ("Freeze: the captured input re-renders with the current settings");

    SimpleTransientAudioProcessor p;
    prepare (p);

    auto input = noise ((int) sr * 3, 0.01f, 21);
    std::vector<int> hits;
    for (int i = 0; i < 10; ++i)
        hits.push_back (6000 + i * 13000);
    addHits (input, hits, { 0.5f });

    auto playFrom = [&] (int from, int to)
    {
        for (int pos = from; pos + 512 <= to; pos += 512)
        {
            auto buffer = toBuffer (input, pos, 512);
            juce::MidiBuffer midi;
            p.processBlock (buffer, midi);
        }
    };

    const auto split = ((int) input[0].size() / 512 - 2) * 512;   // a block boundary
    playFrom (0, split);

    SimpleTransientAudioProcessor::Capture capture;
    p.setCaptureHold (true);
    check (! p.copyCapture (capture), "no copy until the audio thread has let go");

    playFrom (split, (int) input[0].size());
    check (p.copyCapture (capture), "copy once it has");
    check (capture.main.getNumSamples() == (int) std::ceil (SimpleTransientAudioProcessor::captureSeconds * sr),
           "holds the last " + juce::String (SimpleTransientAudioProcessor::captureSeconds) + " s");

    // The newest captured sample is the last input before the hold.
    const auto lastIndex = capture.main.getNumSamples() - 1;
    const auto expectLast = input[0][(size_t) (split - 1)];
    check (std::abs (capture.main.getSample (0, lastIndex) - expectLast) < 1.0e-9f, "in order, newest last");

    FrozenPreview preview;
    preview.load (std::move (capture));

    preview.render ({}, SimpleTransientAudioProcessor::sourceAudio, 0);
    float worst = 0.0f;
    for (int i = 0; i < preview.getLength(); ++i)
        worst = std::max (worst, std::abs (preview.out (0, i) - preview.in (0, i)));
    check (worst < 1.0e-5f, "neutral settings: preview out == in");

    ShaperEngine::Settings boosted;
    boosted.stages[0].gainDb = 12.0f;
    preview.render (boosted, SimpleTransientAudioProcessor::sourceAudio, 0);

    int hitsSeen = 0;
    float inPeak = 0.0f, outPeak = 0.0f;
    for (int i = 0; i < preview.getLength(); ++i)
    {
        hitsSeen += preview.hit (i) ? 1 : 0;
        inPeak = std::max (inPeak, std::abs (preview.in (0, i)));
        outPeak = std::max (outPeak, std::abs (preview.out (0, i)));
    }

    check (outPeak > inPeak * 2.5f, "Attack +12 dB: the preview's hits come out bigger ("
                                        + juce::String (juce::Decibels::gainToDecibels (outPeak / inPeak), 1) + " dB)");
    check (hitsSeen >= 6, "and the preview finds the hits itself (" + juce::String (hitsSeen) + ")");

    preview.render (boosted, SimpleTransientAudioProcessor::sourceAudio, 96);
    float aligned = 0.0f;
    for (int i = 0; i < preview.getLength(); ++i)
        aligned = std::max (aligned, std::abs (preview.out (0, i)));
    check (std::abs (aligned - outPeak) < 0.05f * outPeak, "with lookahead, output still lines up with input");
}

void testStateRoundTrip()
{
    section ("State round trip");

    SimpleTransientAudioProcessor a;
    setParam (a, "body_drive", 7.5f);
    setParam (a, "tail_cutoff", 3000.0f);
    setParam (a, "multiband", 1.0f);
    setParam (a, "source", 2.0f);

    juce::MemoryBlock state;
    a.getStateInformation (state);

    SimpleTransientAudioProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());

    auto value = [&b] (const char* id) { return b.apvts.getRawParameterValue (id)->load(); };
    check (std::abs (value ("body_drive") - 7.5f) < 0.05f, "Body Drive");
    check (std::abs (value ("tail_cutoff") - 3000.0f) < 1.0f, "Tail Cutoff");
    check (value ("multiband") > 0.5f, "Bands");
    check ((int) value ("source") == 2, "Source");
}

} // namespace

//==============================================================================
/** TransientTest --snapshot out.png: renders the editor, after feeding it some hits so
    the scope has something on it. For checking the layout without a host. */
int snapshot (const juce::File& file)
{
    SimpleTransientAudioProcessor p;
    p.setCurrentProgram (1);
    prepare (p, 512);

    auto input = noise ((int) sr * 2, 0.02f, 5);
    std::vector<int> hits;
    for (int i = 0; i < 8; ++i)
        hits.push_back (2000 + i * 12000);
    addHits (input, hits, { 0.8f, 0.4f }, 40.0);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());

    for (int pos = 0; pos + 512 <= (int) input[0].size(); pos += 512)
    {
        auto buffer = toBuffer (input, pos, 512);
        juce::MidiBuffer midi;
        p.processBlock (buffer, midi);
    }

    ScopeView* scope = nullptr;
    for (auto* child : editor->getChildren())
        if (auto* s = dynamic_cast<ScopeView*> (child))
            scope = s;

    if (scope == nullptr)
        return 1;

    auto save = [&] (const juce::String& suffix)
    {
        const auto f = file.getSiblingFile (file.getFileNameWithoutExtension() + suffix + ".png");
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        f.deleteFile();
        juce::FileOutputStream out (f);
        juce::PNGImageFormat png;
        return png.writeImageToStream (image, out);
    };

    // The editor's timer would drive the scope; with no message loop, do it by hand.
    scope->update();
    bool ok = save ("-live");

    scope->setFrozen (true);
    auto buffer = toBuffer (input, 0, 512);   // one block, so the audio thread acknowledges
    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    scope->update();
    scope->setReadoutX (300);
    ok = save ("-frozen") && ok;

    setParam (p, "tail_gain", -20.0f);
    setParam (p, "atk_drive", 18.0f);
    scope->update();
    ok = save ("-tweaked") && ok;

    for (int i = 0; i < 12; ++i)
        scope->zoomAround (300, 0.8);
    ok = save ("-zoom") && ok;

    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;

    if (argc == 3 && juce::String (argv[1]) == "--snapshot")
        return snapshot (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));

    testNeutralIsTransparent();
    testMultibandIsFlat();
    testHitsAtAnyLevel();
    testSteadyMaterialDoesNotTrigger();
    testStagesOverTime();
    testMidiTriggers();
    testLookaheadLeadsTheHit();
    testRetrigger();
    testSidechain();
    testColour();
    testBandAmounts();
    testBlockSizeIndependence();
    testExtremesStayFinite();

    testProcessorMidi();
    testProcessorLookahead();
    testPresets();
    testFrozenPreview();
    testStateRoundTrip();

    std::cout << std::endl << (failures == 0 ? "All tests passed." : juce::String (failures) + " test(s) FAILED.")
              << std::endl;

    return failures == 0 ? 0 : 1;
}
