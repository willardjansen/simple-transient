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

#include "FrozenPreview.h"

namespace
{
    constexpr double prerollSeconds = 0.5;
    constexpr int blockSize = 512;
}

FrozenPreview::FrozenPreview()
    : engine (std::make_unique<ShaperEngine>())
{
}

FrozenPreview::~FrozenPreview() = default;

void FrozenPreview::clear()
{
    length = 0;
}

void FrozenPreview::load (SimpleTransientAudioProcessor::Capture&& newCapture)
{
    capture = std::move (newCapture);

    const auto total = capture.main.getNumSamples();
    output.setSize (2, total);
    probeAttack.assign ((size_t) total, 0.0f);
    probeBody.assign ((size_t) total, 0.0f);
    probeGain.assign ((size_t) total, 0.0f);
    probeHits.assign ((size_t) total, 0);

    engine->prepare (capture.sampleRate, blockSize, 2);

    // A short capture (the plugin had only just started) still gets some pre-roll.
    start = juce::jmin ((int) (prerollSeconds * capture.sampleRate), total / 4);
    shift = 0;
    length = 0;
}

void FrozenPreview::render (const ShaperEngine::Settings& settings, int source, int lookaheadSamples)
{
    const auto total = capture.main.getNumSamples();

    if (total == 0)
        return;

    engine->setLookahead (lookaheadSamples);
    engine->reset();
    shift = engine->getLookahead();
    length = juce::jmax (0, total - start - shift);

    ShaperEngine::Probe probe;
    probe.attack = probeAttack.data();
    probe.body = probeBody.data();
    probe.gainDb = probeGain.data();
    probe.hits = probeHits.data();
    probe.capacity = total;
    engine->setProbe (probe);

    for (int ch = 0; ch < 2; ++ch)
        output.copyFrom (ch, 0, capture.main, ch, 0, total);

    std::vector<int> triggers;
    triggers.reserve (64);

    for (int pos = 0; pos < total; pos += blockSize)
    {
        const auto n = juce::jmin (blockSize, total - pos);

        // Views onto the whole-capture buffers: no copying per block.
        juce::AudioBuffer<float> block (output.getArrayOfWritePointers(), 2, pos, n);
        juce::AudioBuffer<float> side (capture.side.getArrayOfWritePointers(), 2, pos, n);

        const juce::AudioBuffer<float>* detector = nullptr;

        if (source == SimpleTransientAudioProcessor::sourceAudio
            || (source == SimpleTransientAudioProcessor::sourceSidechain && ! capture.hadSidechain))
            detector = &block;
        else if (source == SimpleTransientAudioProcessor::sourceSidechain)
            detector = &side;

        triggers.clear();

        if (source == SimpleTransientAudioProcessor::sourceMidi)
            for (int i = 0; i < n; ++i)
                if (capture.notes[(size_t) (pos + i)] != 0)
                    triggers.push_back (i);

        engine->process (block, detector, triggers.data(), (int) triggers.size(), settings);
    }

    // The engine's own scope is unused here; drop what it produced.
    std::array<ShaperEngine::ScopeFrame, 256> discard;
    while (engine->readScope (discard.data(), (int) discard.size()) > 0) {}
}
