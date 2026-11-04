# Working in this repo

A JUCE 9 VST3/CLAP audio effect: a transient shaper with per-stage colour. Read
`README.md` for the model and `SPEC.md` for the plan and what is done.

## Build and test

```powershell
.\build.ps1          # configure if needed, build Release, run tests, install
```

CMake is **not on PATH**. Use `C:\Program Files\CMake\bin\cmake.exe` if invoking it
directly. Generator `Visual Studio 17 2022 -A x64`.

**Run `TransientTest.exe` after every change to the engine or processor.** A clean
compile is not evidence the shaping is right. `TransientTest.exe --snapshot out.png`
renders the editor (with a preset and some hits on the scope) for layout checks.

Installing fails while a host has the plugin open. Ask for the host to be closed rather
than retrying.

Releases follow the other Simple plugins: bump `project(... VERSION ...)`, write
`RELEASE_NOTES.md` (the workflow reads it), tag `v*` and push the tag.

## Conventions

- JUCE house style: `juce::` qualified, no `using namespace`, Allman braces, space before
  the argument paren, 4 spaces.
- Keep `juce_recommended_warning_flags` clean.
- Audio-thread code allocates nothing. Only `prepare` allocates.
- No namespace-scope objects initialised from another file's statics. The editor once
  copied the stage colours that way: fine in TransientTest, transparent in the DLL
  (no knob rings, no stage headers). `--snapshot` cannot catch this; check in a host.
- Tests set every setting they depend on explicitly. Processor tests must call
  `setRateAndBufferSizeDetails` before `prepareToPlay`, as hosts do.

## Invariants: do not "simplify" these away

- **Neutral is exact.** Default settings pass audio through (within float rounding);
  `testNeutralIsTransparent` pins it. That's why drive adds a DC-blocked *difference*,
  the tilt is a complementary one-pole split, and the filter fades to dry at "Off".
- **Everything is per sample.** Detection, the timeline and every control. That is what
  makes MIDI triggers sample-exact and the output independent of block size
  (`testBlockSizeIndependence`). Don't move control updates to per-block.
- **Detection is a ratio.** Never add an absolute threshold beyond the -60 dBFS floor;
  level independence (`testHitsAtAnyLevel`) is the point.
- **The detector reads the undelayed signal**; the audio is delayed by the lookahead.
  Latency changes are reported on the message thread (AsyncUpdater), never from
  `processBlock`.
- **Colour follows the wideband timeline**, even with Bands on.
- Choice lists (Source, Lookahead, Saturation) are stored by index in users' projects:
  add items only at the end. Parameter IDs are stored too: never rename them.
- Ships as an `Fx` with an event input (NEEDS_MIDI_INPUT) and an optional sidechain
  bus. Ships as VST3 and CLAP; never change the `CLAP_ID`.
