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

#include "ShaperEngine.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float pi = 3.14159265358979f;

    /** One-pole coefficient for a time constant in milliseconds. */
    float onePole (double sampleRate, double ms)
    {
        return (float) (1.0 - std::exp (-1.0 / (ms * 0.001 * sampleRate)));
    }

    inline float dbToGain (float db) noexcept   { return std::exp (db * 0.11512925f); }

    // A hit has to be at least this loud to count, so noise and reverb tails at the
    // bottom of the range don't trigger.
    constexpr float detectorFloor = 0.001f;   // -60 dBFS

    // Sensitivity 0..100% maps to a jump of 12 dB down to 1.5 dB.
    float thresholdForSensitivity (float sensitivity) noexcept
    {
        return 12.0f - 10.5f * std::clamp (sensitivity, 0.0f, 1.0f);
    }
}

//==============================================================================
void OnsetDetector::prepare (double sampleRate)
{
    // Power over 1 ms, then: a fast envelope that follows every rise at once and whose
    // 20 ms release rides over the gaps in a 50 Hz waveform, so bass alone doesn't look
    // like a string of hits; and a slow one that lags the rise by 25 ms, which is the
    // jump we look for.
    powerCoeff  = onePole (sampleRate, 1.0);
    fastRelease = onePole (sampleRate, 20.0);
    slowAttack  = onePole (sampleRate, 25.0);
    slowRelease = onePole (sampleRate, 25.0);
    reset();
}

void OnsetDetector::reset()
{
    power = fast = slow = peakSinceTrigger = 0.0f;
    armed = true;
    sinceTrigger = 1 << 30;
}

bool OnsetDetector::process (float level, float thresholdDb, int holdoffSamples) noexcept
{
    power += powerCoeff * (level * level - power);
    const auto rms = std::sqrt (power);

    fast = rms > fast ? rms : fast + fastRelease * (rms - fast);
    slow += (rms > slow ? slowAttack : slowRelease) * (rms - slow);

    if (sinceTrigger < (1 << 30))
        ++sinceTrigger;

    const auto ratio = fast / (slow + 1.0e-9f);
    const auto threshold = dbToGain (thresholdDb);

    // Armed: the last hit has settled. Not armed, a hit still counts if it jumps above
    // the last one's peak by the threshold: the louder second stroke of a flam.
    const auto freshJump = armed || fast > peakSinceTrigger * threshold;

    if (ratio > threshold && freshJump && fast > detectorFloor && sinceTrigger >= holdoffSamples)
    {
        armed = false;
        sinceTrigger = 0;
        peakSinceTrigger = fast;
        return true;
    }

    if (! armed)
    {
        if (ratio < std::sqrt (threshold))
            armed = true;

        // The hit's own peak is what it reaches within the retrigger time. Tracking it
        // beyond that would compare a later hit's rise against itself.
        if (sinceTrigger < holdoffSamples)
            peakSinceTrigger = std::max (peakSinceTrigger, fast);
    }

    return false;
}

//==============================================================================
void StageTimeline::prepare (double sampleRate)
{
    declick = onePole (sampleRate, 0.3);
    reset();
}

void StageTimeline::reset()
{
    position = idle;
    weights = { 0.0f, 0.0f, 1.0f };
}

StageTimeline::Weights StageTimeline::targetWeights (int pos, int attackSamples, int bodySamples,
                                                     float smooth) noexcept
{
    const auto a = std::max (1, attackSamples);
    const auto b = std::max (1, bodySamples);
    const auto s = std::clamp (smooth, 0.0f, 1.0f);

    // Raised-cosine crossfade over the last `s` of a stage, 0 -> 1.
    auto fade = [s] (int into, int length) -> float
    {
        const auto fadeLength = s * (float) length;
        const auto fadeStart = (float) length - fadeLength;

        if ((float) into < fadeStart || fadeLength <= 0.0f)
            return 0.0f;

        const auto x = ((float) into - fadeStart) / fadeLength;
        return 0.5f - 0.5f * std::cos (pi * x);
    };

    if (pos < a)
    {
        const auto c = fade (pos, a);
        return { 1.0f - c, c, 0.0f };
    }

    if (pos < a + b)
    {
        const auto c = fade (pos - a, b);
        return { 0.0f, 1.0f - c, c };
    }

    return { 0.0f, 0.0f, 1.0f };
}

const StageTimeline::Weights& StageTimeline::advance (int attackSamples, int bodySamples,
                                                      float smooth) noexcept
{
    const auto t = targetWeights (position, attackSamples, bodySamples, smooth);

    if (position < idle)
        ++position;

    for (size_t i = 0; i < weights.size(); ++i)
        weights[i] += declick * (t[i] - weights[i]);

    return weights;
}

//==============================================================================
void Crossover3::prepare (double sampleRate, int numChannels)
{
    const juce::dsp::ProcessSpec spec { sampleRate, 512, (juce::uint32) numChannels };

    for (auto* f : { &lowSplit, &highSplit, &lowAllpass })
        f->prepare (spec);

    lowAllpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    currentLow = currentHigh = 0.0f;
}

void Crossover3::reset()
{
    for (auto* f : { &lowSplit, &highSplit, &lowAllpass })
        f->reset();
}

void Crossover3::setFrequencies (float lowHz, float highHz)
{
    if (lowHz != currentLow)
    {
        lowSplit.setCutoffFrequency (lowHz);
        currentLow = lowHz;
    }

    if (highHz != currentHigh)
    {
        highSplit.setCutoffFrequency (highHz);
        lowAllpass.setCutoffFrequency (highHz);
        currentHigh = highHz;
    }
}

void Crossover3::process (int channel, float x, float& low, float& mid, float& high) noexcept
{
    float lowPart = 0.0f, highPart = 0.0f;
    lowSplit.processSample (channel, x, lowPart, highPart);
    highSplit.processSample (channel, highPart, mid, high);
    low = lowAllpass.processSample (channel, lowPart);
}

//==============================================================================
void ShaperEngine::prepare (double newSampleRate, int /*maxBlockSize*/, int newNumChannels)
{
    sampleRate = newSampleRate;
    numChannels = juce::jlimit (1, 2, newNumChannels);

    detector.prepare (sampleRate);
    timeline.prepare (sampleRate);

    for (auto& d : bandDetectors)  d.prepare (sampleRate);
    for (auto& t : bandTimelines)  t.prepare (sampleRate);

    audioCrossover.prepare (sampleRate, 2);
    detectorCrossover.prepare (sampleRate, 1);

    color.prepare (sampleRate);

    smoothCoeff = onePole (sampleRate, 20.0);

    maxLookahead = (int) std::ceil (maxLookaheadMs * 0.001 * sampleRate);
    delay.setSize (2, maxLookahead + 1);
    lookahead = std::min (lookahead, maxLookahead);

    samplesPerScopeColumn = std::max (1, (int) std::round (sampleRate / scopeColumnsPerSecond));

    reset();
}

void ShaperEngine::reset()
{
    detector.reset();
    timeline.reset();

    for (auto& d : bandDetectors)  d.reset();
    for (auto& t : bandTimelines)  t.reset();

    audioCrossover.reset();
    detectorCrossover.reset();
    bandsRunning = false;

    color.reset();

    delay.clear();
    delayWrite = 0;

    scopeAccumulator = {};
    scopeCount = 0;
    snapSmoothing = true;
    probeIndex = 0;
}

void ShaperEngine::setLookahead (int samples) noexcept
{
    const auto clamped = juce::jlimit (0, maxLookahead, samples);

    if (clamped != lookahead)
    {
        lookahead = clamped;
        delay.clear();
    }
}

void ShaperEngine::setTargets (const Settings& s) noexcept
{
    for (int i = 0; i < numStages; ++i)
    {
        const auto& st = s.stages[(size_t) i];
        target[(size_t) (sGain + i)]   = st.gainDb;
        target[(size_t) (sDrive + i)]  = st.driveDb;
        target[(size_t) (sTone + i)]   = st.toneDb;
        target[(size_t) (sCutoff + i)] = std::log2 (std::clamp (st.cutoffHz, 20.0f, 20000.0f));
        target[(size_t) (sWidth + i)]  = st.width;
    }

    for (int b = 0; b < numBands; ++b)
        target[(size_t) (sBandAmount + b)] = s.bandAmount[(size_t) b];

    target[sResonance] = s.resonance;
    target[sMix] = s.mix;
    target[sOutput] = s.outputDb;
    target[sMultiband] = s.multiband ? 1.0f : 0.0f;

    if (snapSmoothing)
    {
        current = target;
        snapSmoothing = false;
    }
}

void ShaperEngine::process (juce::AudioBuffer<float>& audio,
                            const juce::AudioBuffer<float>* detectorSource,
                            const int* triggers, int numTriggers,
                            const Settings& settings) noexcept
{
    const auto numSamples = audio.getNumSamples();
    const auto channels = std::min (numChannels, audio.getNumChannels());

    if (numSamples == 0 || channels == 0)
        return;

    setTargets (settings);
    audioCrossover.setFrequencies (settings.crossoverLowHz, settings.crossoverHighHz);
    detectorCrossover.setFrequencies (settings.crossoverLowHz, settings.crossoverHighHz);

    const auto attackSamples = std::max (1, (int) std::round (settings.attackMs * 0.001 * sampleRate));
    const auto bodySamples = std::max (1, (int) std::round (settings.bodyMs * 0.001 * sampleRate));
    const auto holdoff = (int) std::round (settings.retriggerMs * 0.001 * sampleRate);
    const auto thresholdDb = thresholdForSensitivity (settings.sensitivity);

    const auto detectorChannels = detectorSource != nullptr
                                    ? std::min (2, detectorSource->getNumChannels()) : 0;

    std::array<float*, 2> io { audio.getWritePointer (0),
                               audio.getWritePointer (channels > 1 ? 1 : 0) };
    std::array<float*, 2> ring { delay.getWritePointer (0), delay.getWritePointer (1) };
    const auto ringSize = delay.getNumSamples();

    int nextTrigger = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        // ------------------------------------------------------------ smoothing
        for (size_t k = 0; k < current.size(); ++k)
            current[k] += smoothCoeff * (target[k] - current[k]);

        // Bands switch on and off with a crossfade. Starting the band machinery from
        // a clean state, rather than wherever it was left, keeps old hits out of it.
        const auto multibandMix = current[sMultiband];
        const auto bandsWanted = settings.multiband || multibandMix > 1.0e-4f;

        if (bandsWanted && ! bandsRunning)
        {
            audioCrossover.reset();
            detectorCrossover.reset();
            for (auto& d : bandDetectors)  d.reset();
            for (auto& t : bandTimelines)  t.reset();
        }

        bandsRunning = bandsWanted;

        // ------------------------------------------------------------ detection
        bool midiHit = false;

        while (nextTrigger < numTriggers && triggers[nextTrigger] <= i)
        {
            midiHit = true;
            ++nextTrigger;
        }

        bool hit = midiHit;
        std::array<bool, numBands> bandHit { midiHit, midiHit, midiHit };

        if (detectorChannels > 0)
        {
            float level = 0.0f;
            float mono = 0.0f;

            for (int ch = 0; ch < detectorChannels; ++ch)
            {
                const auto x = detectorSource->getSample (ch, i);
                level = std::max (level, std::abs (x));
                mono += x;
            }

            hit = detector.process (level, thresholdDb, holdoff) || hit;

            if (bandsRunning)
            {
                std::array<float, numBands> band {};
                detectorCrossover.process (0, mono / (float) detectorChannels, band[0], band[1], band[2]);

                for (size_t b = 0; b < numBands; ++b)
                    bandHit[b] = bandDetectors[b].process (std::abs (band[b]), thresholdDb, holdoff) || bandHit[b];
            }
        }

        if (hit)
        {
            timeline.trigger();
            triggerCount.fetch_add (1, std::memory_order_relaxed);
        }

        const auto& w = timeline.advance (attackSamples, bodySamples, settings.smooth);

        std::array<const StageTimeline::Weights*, numBands> bandWeights { &w, &w, &w };

        if (bandsRunning)
        {
            for (size_t b = 0; b < numBands; ++b)
            {
                if (bandHit[b])
                    bandTimelines[b].trigger();

                bandWeights[b] = &bandTimelines[b].advance (attackSamples, bodySamples, settings.smooth);
            }
        }

        // ------------------------------------------------------------ lookahead
        std::array<float, 2> dry {};

        for (int ch = 0; ch < channels; ++ch)
        {
            if (lookahead == 0)
            {
                dry[(size_t) ch] = io[(size_t) ch][i];
            }
            else
            {
                ring[(size_t) ch][delayWrite] = io[(size_t) ch][i];
                auto read = delayWrite - lookahead;
                if (read < 0)
                    read += ringSize;
                dry[(size_t) ch] = ring[(size_t) ch][read];
            }
        }

        if (lookahead > 0 && ++delayWrite >= ringSize)
            delayWrite = 0;

        // ------------------------------------------------------------ colour
        ColorChain::Controls controls;
        controls.driveDb   = blend (w, &current[sDrive]);
        controls.toneDb    = blend (w, &current[sTone]);
        controls.cutoffHz  = std::exp2 (blend (w, &current[sCutoff]));
        controls.width     = blend (w, &current[sWidth]);
        controls.resonance = current[sResonance];
        controls.satType   = settings.satType;

        std::array<float, 2> wet = dry;
        color.process (wet.data(), channels, controls);

        // ------------------------------------------------------------ shape
        const auto wideGainDb = blend (w, &current[sGain]);
        const auto wideGain = dbToGain (wideGainDb);

        std::array<float, 2> shaped {};

        if (! bandsRunning)
        {
            for (int ch = 0; ch < channels; ++ch)
                shaped[(size_t) ch] = wet[(size_t) ch] * wideGain;
        }
        else
        {
            std::array<float, numBands> bandGain {};

            for (size_t b = 0; b < numBands; ++b)
                bandGain[b] = dbToGain (current[sBandAmount + b] * blend (*bandWeights[b], &current[sGain]));

            for (int ch = 0; ch < channels; ++ch)
            {
                float low = 0, mid = 0, high = 0;
                audioCrossover.process (ch, wet[(size_t) ch], low, mid, high);
                const auto bands = low * bandGain[0] + mid * bandGain[1] + high * bandGain[2];
                const auto wide = wet[(size_t) ch] * wideGain;
                shaped[(size_t) ch] = wide + multibandMix * (bands - wide);
            }
        }

        // ------------------------------------------------------------ mix, output
        const auto mix = current[sMix];
        const auto outGain = dbToGain (current[sOutput]);
        float inPeak = 0.0f, outPeak = 0.0f;

        for (int ch = 0; ch < channels; ++ch)
        {
            const auto d = dry[(size_t) ch];
            const auto y = (d + mix * (shaped[(size_t) ch] - d)) * outGain;
            io[(size_t) ch][i] = y;
            inPeak = std::max (inPeak, std::abs (d));
            outPeak = std::max (outPeak, std::abs (y));
        }

        // ------------------------------------------------------------ scope
        auto& acc = scopeAccumulator;
        acc.inPeak = std::max (acc.inPeak, inPeak);
        acc.outPeak = std::max (acc.outPeak, outPeak);
        acc.attack += w[0];
        acc.body += w[1];
        acc.gainDb += wideGainDb;
        acc.trigger = acc.trigger || hit;

        if (probe.attack != nullptr && probeIndex < probe.capacity)
        {
            probe.attack[probeIndex] = w[0];
            probe.body[probeIndex] = w[1];
            probe.gainDb[probeIndex] = wideGainDb;
            probe.hits[probeIndex] = hit ? 1 : 0;
            ++probeIndex;
        }

        if (++scopeCount >= samplesPerScopeColumn)
        {
            const auto n = (float) scopeCount;
            acc.attack /= n;
            acc.body /= n;
            acc.gainDb /= n;
            pushScope (acc);
            acc = {};
            scopeCount = 0;
        }
    }
}

void ShaperEngine::pushScope (const ScopeFrame& frame) noexcept
{
    // Dropped when the editor isn't reading.
    const auto scope = scopeFifo.write (1);

    if (scope.blockSize1 > 0)
        scopeBuffer[(size_t) scope.startIndex1] = frame;
    else if (scope.blockSize2 > 0)
        scopeBuffer[(size_t) scope.startIndex2] = frame;
}

int ShaperEngine::readScope (ScopeFrame* dest, int maxFrames) noexcept
{
    const auto scope = scopeFifo.read (std::min (maxFrames, scopeFifo.getNumReady()));

    for (int i = 0; i < scope.blockSize1; ++i)
        dest[i] = scopeBuffer[(size_t) (scope.startIndex1 + i)];

    for (int i = 0; i < scope.blockSize2; ++i)
        dest[scope.blockSize1 + i] = scopeBuffer[(size_t) (scope.startIndex2 + i)];

    return scope.blockSize1 + scope.blockSize2;
}
