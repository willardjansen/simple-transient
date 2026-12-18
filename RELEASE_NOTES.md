## Simple Transient 0.1.0

The first release: a free VST3/CLAP transient shaper that doesn't stop at level. Every hit
is split into **Attack**, **Body** and **Tail**, and each stage gets its own gain and its
own colour. A snare can have a crunchy, bright, narrow crack that relaxes into a clean,
darker, wide ring.

- **Colour per stage.** Gain, Drive, Tone, Cutoff and Width for each stage, with four
  saturation types (Soft, Tube, Hard, Fold). **Smooth** sets how gradually one stage
  hands over to the next.
- **Finds hits at any level.** Ghost notes and rimshots trigger alike. You can also
  trigger from a **sidechain** (shape a bass by the kick) or from **MIDI** notes.
- **Freeze.** Capture the last couple of seconds and see each knob reshape the same hits,
  with zoom, pan and a readout of the change in dB.
- **Bands.** Split into low, mid and high. Each band finds its own hits and takes its own
  amount of the stage gains.
- **Lookahead** of 1, 2 or 5 ms catches the very start of a hit. Hosts compensate the
  latency.
- **8 presets**, from Punchy Drums and Tight Kick to Lo-Fi Tail and Multiband Punch.

Known limits: heavy Hard or Fold drive can alias, as there is no oversampling yet. With
Bands on and Mix below 100% there is mild phasing around the crossovers.

**Windows and macOS** (universal), VST3 and CLAP. The macOS build has not been tested in a
DAW yet. **Tested in Cubase on Windows** (audio trigger, presets and Freeze). Sidechain and
MIDI triggering, Lookahead, Bands, Ableton Live and Bitwig should work but are untested in
a host. See `INSTALL.md` in the download for setup and routing.
