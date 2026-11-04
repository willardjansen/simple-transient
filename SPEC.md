# Simple Transient: spec

## 1. Why

Willard uses Kilohearts Transient Shaper and Cubase's EnvelopeShaper. Both only move
level. This one shapes level per stage of a hit **and colours each stage**, which
neither does. Chosen on 2026-11-04: stage chains (over drawn curves or a plain
transient/body split), audio detection with MIDI and sidechain options, and optional
3-band.

## 2. Signal flow

```
input ──> lookahead delay ──> colour ──> stage gain ──> mix with dry ──> output
  │                            ▲          ▲  (wideband, or per band
  │                            │          │   through an LR4 3-way split)
  └─> detector(s) ──> stage timeline(s)
       (input, sidechain or MIDI notes)
```

- Colour follows the **wideband** timeline. With Bands on, each band has its own
  detector and timeline for its gain; the colour still follows the whole signal.
- Colour comes before gain so the stage gains stay exactly as set; drive on Attack
  still crunches the hit because the hit itself is loud.

## 3. Done (v0.1)

- [x] Level-independent onset detection: 1 ms power, fast (instant/20 ms) vs slow
      (25/25 ms) envelopes, ratio threshold from Sensitivity (12 dB down to 1.5 dB),
      -60 dBFS floor, hysteresis re-arm, flam rule, Retrigger minimum gap.
- [x] Stage timeline with raised-cosine crossfades (Smooth) and a 0.3 ms declick.
- [x] Per stage: Gain, Drive, Tone (tilt around 1 kHz), Cutoff (TPT SVF, "Off" at the
      top), Width. Times for Attack and Body.
- [x] Saturation types Soft, Tube, Hard, Fold; DC-blocked difference so no drive is exact.
- [x] Trigger source Audio / Sidechain (falls back to input) / MIDI note-ons.
- [x] Lookahead Off/1/2/5 ms, reported as latency (message thread, AsyncUpdater).
- [x] Bands: LR4 crossovers, allpass-compensated low band (sums flat), per-band
      detectors and amounts, 20 ms crossfade on/off.
- [x] Parameter smoothing (20 ms) on everything continuous.
- [x] Scope with stage colours, gain line and hit ticks.
- [x] Freeze: 2.5 s input capture (with sidechain and note-ons), re-rendered by a
      private engine on every parameter change; In/Out lanes, zoom, pan, readout.
- [x] 8 factory presets, also exposed as host programs.
- [x] Headless tests: transparency, flat bands, level independence, no false triggers,
      stage gains in order, MIDI timing, lookahead, retrigger, sidechain, colour,
      band amounts, block-size independence, extremes, processor MIDI/latency/presets/state.

## 4. Not yet tried

- Any DAW. First: Cubase (insert on a drum bus; MIDI-track trigger; sidechain on a
  bass from a kick), then Live 12, then Bitwig (CLAP).

## 5. Known limits

- Saturation runs without oversampling, so heavy Fold/Hard drive aliases.
- With Bands on and Mix below 100%, the dry path doesn't go through the crossover's
  allpass, so there is mild phasing around the crossovers.
- Body and Attack times are in ms only, not tempo-synced.

## 6. Later ideas

- Oversampling (2x/4x) for the colour stage.
- Tempo-synced stage times.
- Band solo / listen, and per-band Sensitivity.
- Velocity from MIDI (or hit strength) scaling the stage amounts.
- A stage-gain curve editor on the scope (drag the stage boundaries).
- Detector HPF/focus for kick-bleed in overheads.
