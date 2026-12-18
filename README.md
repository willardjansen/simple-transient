# Simple Transient

A free VST3/CLAP transient shaper that doesn't stop at level. Every hit is split into
three stages, **Attack**, **Body** and **Tail**, and each stage gets its own gain *and*
its own colour: saturation, tone tilt, a low-pass filter and stereo width. So a snare
can have a crunchy, bright, narrow crack that relaxes into a clean, darker, wide ring,
and the whole thing follows every hit.

The design and what's left to do are in [SPEC.md](SPEC.md).

## How it works

```
       hit
        |-- ATTACK --|------- BODY -------|----------- TAIL ----------- (next hit)
gain    |   +6 dB    |       -2 dB        |           -8 dB
drive   |   12 dB    |        3 dB        |            0 dB
tone    |   +3 dB    |       -1 dB        |           -4 dB
cutoff  |    Off     |       8 kHz        |          2 kHz
width   |    70%     |       100%         |           150%
```

**Finding hits.** Two envelopes follow the level, a fast one and a slow one, and a hit
is where the fast one jumps above the slow one. It's a ratio, so a ghost note and a
rimshot trigger alike, and **Sensitivity** sets how big the jump must be. **Retrigger**
is the shortest gap between hits. A louder second stroke of a flam still counts.

**Stages.** **Time** sets how long Attack and Body last; Tail runs until the next hit.
**Smooth** sets how gradually each stage hands over to the next, from a hard switch to
a crossfade over the whole stage. Every control is blended across the stages sample by
sample, so nothing clicks.

**Trigger.** Hits come from the track itself (**Audio**), from the sidechain input
(**Sidechain**, e.g. shape a bass by the kick), or from **MIDI** notes sent to the
plugin, for exact, programmed control.

**Lookahead** (Off, 1, 2 or 5 ms) delays the audio so Attack starts just before the
hit and catches its first milliseconds. Hosts compensate the latency.

**Bands.** Turn on **Bands** to split the audio into low, mid and high. Each band finds
its own hits and gets its own amount of the stage gains, so the kick's low end can
punch harder while the hi-hats' clicks are softened. The colour always follows the
whole signal.

**Output.** **Saturation** picks the type the Drive knobs use (Soft, Tube, Hard, Fold),
**Resonance** the stage filters' resonance, then **Mix** and **Output**.

The display shows the last two seconds live: input and output levels, the stage each moment
was in as a colour behind them, the stage gain as a white line, and a tick per hit.

**Freeze** (or click the display) captures the last couple of seconds of *input* and
re-runs it through the current settings every time a control changes, so you see each
knob reshape the same hits. Input and output get their own lanes on one scale; the
mouse wheel zooms, dragging pans, double-click fits, and hovering reads out the stage,
stage gain, levels and the change in dB at that moment.

## Presets

Init, Punchy Drums, Tight Kick, Crunchy Attack, Soft Smack, Lo-Fi Tail, Wide Tail,
Multiband Punch.

## Building

Windows, Visual Studio 2022, CMake:

```powershell
.\build.ps1          # configure if needed, build, run TransientTest, install VST3 + CLAP
```

JUCE 9.0.1 is used from a local `JUCE/` checkout if present (gitignored), otherwise
fetched. `TransientTest.exe --snapshot out.png` renders the editor without a host.

## Status

Engine, detection (audio, sidechain, MIDI), bands, colour, presets and the editor are
done, with headless checks for each. Tested in Cubase on
macOS, and in Cubase, Bitwig and Ableton Live on Windows.

## Licence

GNU AGPLv3, as JUCE's free licence requires. See [LICENSE](LICENSE).
