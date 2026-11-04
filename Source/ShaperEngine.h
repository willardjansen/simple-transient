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

#include "ColorChain.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <cstdint>

//==============================================================================
/** Finds the start of each hit, whatever its level.

    The level is first smoothed as power over about a millisecond, so noisy material
    (hats, cymbals) reads as a steady level rather than a string of peaks. Two envelopes
    follow that: a fast one and a slow one. A hit is where the fast one jumps above the
    slow one by more than the threshold. Both are ratios, so a soft
    hit and a loud one trigger alike. After a trigger it re-arms once the jump has
    settled to half the threshold, so the ringing of a single hit doesn't fire twice.
    Before that, only a jump of the threshold above the last hit's peak counts (the
    louder second stroke of a flam). The retrigger time is a minimum gap on top.
*/
class OnsetDetector
{
public:
    void prepare (double sampleRate);
    void reset();

    /** Feed the rectified level of one sample. True on the sample a hit starts. */
    bool process (float level, float thresholdDb, int holdoffSamples) noexcept;

    float getFast() const noexcept   { return fast; }
    float getSlow() const noexcept   { return slow; }

private:
    float powerCoeff = 0, fastRelease = 0, slowAttack = 0, slowRelease = 0;
    float power = 0, fast = 0, slow = 0, peakSinceTrigger = 0;
    bool armed = true;
    int sinceTrigger = 1 << 30;
};

//==============================================================================
/** Where a hit is in its life: Attack, then Body, then Tail until the next hit.

    Returns a weight per stage, summing to one, that crossfades between them: the last
    Smooth fraction of Attack fades into Body, the last Smooth fraction of Body into
    Tail. A short fixed declick (0.3 ms) keeps a retrigger from stepping.
*/
class StageTimeline
{
public:
    using Weights = std::array<float, 3>;

    void prepare (double sampleRate);
    void reset();
    void trigger() noexcept                  { position = 0; }

    /** Advances one sample and returns the stage weights for it. */
    const Weights& advance (int attackSamples, int bodySamples, float smooth) noexcept;

    static Weights targetWeights (int position, int attackSamples, int bodySamples, float smooth) noexcept;

    const Weights& getWeights() const noexcept   { return weights; }

private:
    static constexpr int idle = 1 << 30;

    int position = idle;
    float declick = 1.0f;
    Weights weights { 0.0f, 0.0f, 1.0f };
};

//==============================================================================
/** Three bands from two Linkwitz-Riley crossovers. The low band goes through an allpass
    matched to the upper crossover, so the three bands sum back flat. */
class Crossover3
{
public:
    void prepare (double sampleRate, int numChannels);
    void reset();
    void setFrequencies (float lowHz, float highHz);

    void process (int channel, float x, float& low, float& mid, float& high) noexcept;

private:
    juce::dsp::LinkwitzRileyFilter<float> lowSplit, highSplit, lowAllpass;
    float currentLow = 0.0f, currentHigh = 0.0f;
};

//==============================================================================
/** The whole effect, sample by sample. Owns no parameters: the processor fills in a
    Settings every block. */
class ShaperEngine
{
public:
    static constexpr int numStages = 3;
    static constexpr int numBands = 3;
    static constexpr double maxLookaheadMs = 5.0;

    enum Stage { attack = 0, body, tail };

    struct StageSettings
    {
        float gainDb = 0.0f;
        float driveDb = 0.0f;
        float toneDb = 0.0f;
        float cutoffHz = 20000.0f;
        float width = 1.0f;
    };

    struct Settings
    {
        std::array<StageSettings, numStages> stages {};

        float attackMs = 15.0f;
        float bodyMs = 150.0f;
        float smooth = 0.5f;          // 0..1

        float sensitivity = 0.5f;     // 0..1
        float retriggerMs = 40.0f;

        bool multiband = false;
        float crossoverLowHz = 150.0f;
        float crossoverHighHz = 2500.0f;
        std::array<float, numBands> bandAmount { 1.0f, 1.0f, 1.0f };

        int satType = ColorChain::soft;
        float resonance = 0.0f;       // 0..1

        float mix = 1.0f;             // 0..1
        float outputDb = 0.0f;
    };

    /** One column of the editor's scope: a short stretch of audio, summarised. */
    struct ScopeFrame
    {
        float inPeak = 0.0f;
        float outPeak = 0.0f;
        float attack = 0.0f;      // average stage weights over the stretch
        float body = 0.0f;
        float gainDb = 0.0f;      // the wideband stage gain
        bool trigger = false;
    };

    static constexpr int scopeColumnsPerSecond = 400;
    static constexpr int scopeFifoSize = 4096;

    //==============================================================================
    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** The audio is delayed by this much so the stages can start before the hit. */
    void setLookahead (int samples) noexcept;
    int getLookahead() const noexcept                 { return lookahead; }
    int getMaxLookahead() const noexcept              { return maxLookahead; }

    /** Processes `audio` in place.

        detector:  the signal to find hits in (the input itself, or a sidechain), or
                   nullptr when hits come only from `triggers`.
        triggers:  sample positions in this block where a hit starts (MIDI notes),
                   ascending.
    */
    void process (juce::AudioBuffer<float>& audio,
                  const juce::AudioBuffer<float>* detector,
                  const int* triggers, int numTriggers,
                  const Settings&) noexcept;

    /** UI thread: takes up to maxFrames scope columns, oldest first. */
    int readScope (ScopeFrame* dest, int maxFrames) noexcept;

    /** How many hits the wideband detector (or MIDI) has started. */
    int getTriggerCount() const noexcept              { return triggerCount.load(); }

    /** Optional per-sample recording of the stage weights, gain and hits, for the
        editor's frozen preview (which runs its own engine). Indexes count from reset. */
    struct Probe
    {
        float* attack = nullptr;
        float* body = nullptr;
        float* gainDb = nullptr;
        uint8_t* hits = nullptr;
        int capacity = 0;
    };

    void setProbe (const Probe& p) noexcept          { probe = p; probeIndex = 0; }

private:
    // Everything that follows a parameter, smoothed per sample (20 ms) so automation
    // never zips. Gains and tone in dB, cutoff in octaves.
    enum Smoothed
    {
        sGain = 0,
        sDrive = sGain + numStages,
        sTone = sDrive + numStages,
        sCutoff = sTone + numStages,
        sWidth = sCutoff + numStages,
        sBandAmount = sWidth + numStages,
        sResonance = sBandAmount + numBands,
        sMix,
        sOutput,
        sMultiband,
        numSmoothed
    };

    void setTargets (const Settings&) noexcept;
    void pushScope (const ScopeFrame&) noexcept;

    static float blend (const StageTimeline::Weights& w, const float* perStage) noexcept
    {
        return w[0] * perStage[0] + w[1] * perStage[1] + w[2] * perStage[2];
    }

    double sampleRate = 44100.0;
    int numChannels = 2;

    OnsetDetector detector;
    StageTimeline timeline;
    std::array<OnsetDetector, numBands> bandDetectors;
    std::array<StageTimeline, numBands> bandTimelines;
    Crossover3 audioCrossover, detectorCrossover;
    bool bandsRunning = false;

    ColorChain color;

    std::array<float, numSmoothed> current {}, target {};
    float smoothCoeff = 0.0f;
    bool snapSmoothing = true;

    // Lookahead delay, one ring per channel.
    juce::AudioBuffer<float> delay;
    int delayWrite = 0;
    int lookahead = 0;
    int maxLookahead = 0;

    // Scope.
    std::array<ScopeFrame, scopeFifoSize> scopeBuffer {};
    juce::AbstractFifo scopeFifo { scopeFifoSize };
    ScopeFrame scopeAccumulator;
    int scopeCount = 0;
    int samplesPerScopeColumn = 110;

    std::atomic<int> triggerCount { 0 };

    Probe probe;
    int probeIndex = 0;
};
