# Simple Transient: installing and routing

A transient shaper that colours each stage of a hit.

---

## Install

### Windows

Unzip and put `Simple Transient.vst3` in:

```
C:\Program Files\Common Files\VST3\
```

For **Bitwig** (and Reaper, Studio One and other CLAP hosts), you can use
`Simple Transient.clap` instead. Put it in:

```
C:\Program Files\Common Files\CLAP\
```

Then rescan plugins in your DAW.

### macOS

The build is universal (Apple Silicon and Intel) and needs macOS 11 or later. It has not
been tested in a DAW on macOS yet. Unzip and put `Simple Transient.vst3` in:

```
/Library/Audio/Plug-Ins/VST3/
```

For CLAP hosts, put `Simple Transient.clap` in:

```
/Library/Audio/Plug-Ins/CLAP/
```

To install for your user only, use the same folders under `~/Library/Audio/Plug-Ins/`.

The build is not signed with a Developer ID or notarised, so macOS blocks a downloaded
copy and your DAW may report it as broken. Clear the quarantine flag once, in Terminal:

```
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Simple Transient.vst3"
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/CLAP/Simple Transient.clap"
```

Then rescan plugins in your DAW.

---

## Basic use

Put **Simple Transient** on an insert of any audio, instrument, group or drum bus
track. With **Trigger** on **Audio** it finds the hits by itself. Pick a preset, or
start from **Init** and raise **Attack Gain** for punch or lower **Tail Gain** to
tighten. The ticks at the top of the display show each hit it found. Adjust
**Sensitivity** if it misses hits or finds too many.

## Triggering from a sidechain (optional)

Set **Trigger** to **Sidechain**, then route the other track into the plugin's
sidechain input. If nothing is connected it falls back to the track itself, and the
plugin window says so.

- **Cubase** (untested): click the sidechain button at the top of the plugin window
  to activate the input, then on the source track add a Send to
  `Simple Transient - Side-Chain`.
- **Ableton Live** (untested): in the device, open the sidechain section and pick the
  source track under **Audio From**.

## Triggering from MIDI (optional)

Set **Trigger** to **MIDI**. Every note-on starts a hit, whatever the note.

- **Cubase** (untested): create a MIDI track and set its **output** to
  **Simple Transient**, listed by the track and slot it sits in, such as
  `Drums 01: Ins. 1 - Simple Transient`.
- **Ableton Live** (untested): create a MIDI track, set **MIDI To** to the track with
  the plugin, and in the dropdown underneath pick **Simple Transient**.
- **Bitwig** (untested): route a note track's output to the plugin, or use the Note
  Receiver device.

---

## Controls

| Control | What it does |
| --- | --- |
| **Time** (Attack, Body) | How long the stage lasts. Tail runs until the next hit. |
| **Gain** | Level during the stage. |
| **Drive** | Saturation during the stage, of the type set under Output. |
| **Tone** | Tilts bright (+) or dark (−) around 1 kHz during the stage. |
| **Cutoff** | Low-pass filter during the stage. All the way up is Off. |
| **Width** | Stereo width during the stage: 0% mono, 100% unchanged, 200% extra wide. |
| **Trigger** | Audio, Sidechain or MIDI. |
| **Lookahead** | Off, 1, 2 or 5 ms. Starts Attack just before the hit. Adds that much latency. |
| **Sensitivity** | How small a jump in level counts as a hit. The same for loud and quiet material. |
| **Retrigger** | The shortest time between two hits. |
| **Smooth** | How gradually each stage hands over to the next. |
| **Bands** | Low, mid and high each find their own hits and take their own amount of the stage gains. |
| **Low / Mid, Mid / High** | The crossover frequencies. |
| **Low, Mid, High** | How much of the stage gains each band gets, 0–200%. |
| **Saturation** | Soft, Tube, Hard or Fold. |
| **Resonance** | Resonance of the stage filters. |
| **Mix** | Blend of the shaped sound with the original. |
| **Output** | Output level. |

---

Free and open source under the GNU AGPLv3.
