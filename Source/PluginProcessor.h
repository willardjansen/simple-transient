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

#include "ShaperEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <vector>

//==============================================================================
/** A transient shaper that splits every hit into Attack, Body and Tail, and gives each
    stage its own level and its own colour: drive, tone, low-pass and width.

    Hits are found in the audio itself (level-independent), in a sidechain, or come from
    MIDI notes. With Bands on, the low, mid and high bands each find their own hits and
    shape their own level; the colour always follows the whole signal.

    Signal flow: lookahead delay -> colour (stage-blended) -> stage gain (wideband or per
    band) -> mix with the delayed dry -> output.
*/
class SimpleTransientAudioProcessor final : public juce::AudioProcessor,
                                            private juce::AsyncUpdater
{
public:
    enum Source { sourceAudio = 0, sourceSidechain, sourceMidi };

    static const char* const stageIds[ShaperEngine::numStages];      // "atk", "body", "tail"
    static const char* const stageNames[ShaperEngine::numStages];    // "Attack", ...
    static const char* const bandIds[ShaperEngine::numBands];        // "low", "mid", "high"

    /** e.g. stageParamId (1, "drive") == "body_drive" */
    static juce::String stageParamId (int stage, const char* what);

    static juce::StringArray getSourceNames()      { return { "Audio", "Sidechain", "MIDI" }; }
    static juce::StringArray getLookaheadNames()   { return { "Off", "1 ms", "2 ms", "5 ms" }; }
    static juce::StringArray getSatTypeNames()     { return { "Soft", "Tube", "Hard", "Fold" }; }
    static double lookaheadMs (int index) noexcept;

    //==============================================================================
    SimpleTransientAudioProcessor();
    ~SimpleTransientAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                            { return true; }

    const juce::String getName() const override                { return JucePlugin_Name; }

    // MIDI in gives the plug-in an event input, so a MIDI track can trigger the stages.
    bool acceptsMidi() const override                          { return true; }
    bool producesMidi() const override                         { return false; }
    bool isMidiEffect() const override                         { return false; }
    double getTailLengthSeconds() const override               { return 0.0; }

    // The factory presets, also offered to hosts as programs.
    int getNumPrograms() override;
    int getCurrentProgram() override                           { return currentPreset; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    /** Fills a Settings from the current parameter values. */
    ShaperEngine::Settings readSettings() const;

    /** Whether the sidechain bus is connected and enabled right now. */
    bool isSidechainActive() const noexcept                    { return sidechainActive.load(); }

    ShaperEngine& getEngine() noexcept                         { return engine; }

    //==============================================================================
    /** The last few seconds of raw input, for the editor's frozen preview, which
        re-runs it through the current settings whenever they change. */
    static constexpr double captureSeconds = 2.5;

    struct Capture
    {
        double sampleRate = 44100.0;
        bool hadSidechain = false;
        juce::AudioBuffer<float> main, side;   // 2 channels each, oldest first
        std::vector<uint8_t> notes;             // 1 where a note-on fell
    };

    /** UI thread. Holding stops the audio thread writing; copyCapture succeeds once it
        has acknowledged, from the next audio block on. */
    void setCaptureHold (bool) noexcept;
    bool copyCapture (Capture&, bool force = false);

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void handleAsyncUpdate() override;

    struct StageParams
    {
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* drive = nullptr;
        std::atomic<float>* tone = nullptr;
        std::atomic<float>* cutoff = nullptr;
        std::atomic<float>* width = nullptr;
    };

    std::array<StageParams, ShaperEngine::numStages> stageParams;
    std::array<std::atomic<float>*, ShaperEngine::numBands> bandAmountParams {};

    std::atomic<float>* attackTimeParam  = nullptr;
    std::atomic<float>* bodyTimeParam    = nullptr;
    std::atomic<float>* smoothParam      = nullptr;
    std::atomic<float>* sourceParam      = nullptr;
    std::atomic<float>* sensitivityParam = nullptr;
    std::atomic<float>* retriggerParam   = nullptr;
    std::atomic<float>* lookaheadParam   = nullptr;
    std::atomic<float>* multibandParam   = nullptr;
    std::atomic<float>* xoverLowParam    = nullptr;
    std::atomic<float>* xoverHighParam   = nullptr;
    std::atomic<float>* satTypeParam     = nullptr;
    std::atomic<float>* resonanceParam   = nullptr;
    std::atomic<float>* mixParam         = nullptr;
    std::atomic<float>* outputParam      = nullptr;

    ShaperEngine engine;
    double currentSampleRate = 44100.0;

    // Note-on positions for the block, gathered without allocating.
    static constexpr int maxTriggersPerBlock = 256;
    std::array<int, maxTriggersPerBlock> triggers {};

    // The lookahead the engine runs with. Reporting it to the host has to happen on the
    // message thread, so a change on the audio thread is handed over.
    std::atomic<int> engineLookahead { 0 };

    std::atomic<bool> sidechainActive { false };

    void writeCapture (const juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* side,
                       int numNotes) noexcept;

    // The capture ring. Written by the audio thread unless held; read by the UI only
    // while held and acknowledged. The lock is only between prepare and the UI copy.
    juce::AudioBuffer<float> captureMain, captureSide;
    std::vector<uint8_t> captureNotes;
    int captureWrite = 0, captureFilled = 0;
    bool captureHadSide = false;
    std::atomic<bool> captureHold { false }, captureHeld { false };
    juce::CriticalSection captureLock;
    int currentPreset = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleTransientAudioProcessor)
};
