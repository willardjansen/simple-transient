# Next session

Where things stand (2026-11-04): v0.1 is built, pushed to the private repo, and tried in
Cubase on an audio track. Presets, knobs, Freeze and the preset-name sync all work.
Nothing else has been tested in a host yet. Long-term ideas stay in `SPEC.md` §6; this
is the short list.

## 1. Quick doc fixes

- [ ] README "Status" still says *Not yet tried in a DAW*: change it to tested in
      Cubase (audio trigger, presets, Freeze).
- [ ] SPEC §4: tick off what was tried in Cubase, keep the rest.

## 2. Test in Cubase (what hasn't been tried)

- [ ] **Sidechain:** kick → bass with Trigger = Sidechain and Tail Gain down. Does the
      sidechain button and `Side-Chain` send routing match INSTALL.md?
- [ ] **MIDI trigger:** MIDI track output → Simple Transient, Trigger = MIDI. Do hits
      land exactly on the notes?
- [ ] **Lookahead:** set 5 ms and check the track stays in time with the others
      (latency compensation) and that changing it while playing doesn't glitch.
- [ ] **Bands:** Multiband Punch on a full drum loop; listen for phasing with Mix < 100%
      (a known limit, see SPEC §5).
- [ ] **Freeze while stopped:** Cubase may stop calling plugins that get silence. Freeze
      with the transport stopped. Does it show the last capture after the short wait?
- [ ] Mono track: does it load and behave?

## 3. Other hosts

- [ ] **Ableton Live 12:** load the VST3, check the sidechain (Audio From) and MIDI
      routing steps in INSTALL.md, and take a routing screenshot for the docs as for
      Simple Arp.
- [ ] **Bitwig:** load the CLAP, check MIDI via Note Receiver and the sidechain, and
      check the window across monitors with different scaling (the CLAP patch).

## 4. Release v0.1.0 (when happy)

- [ ] Update INSTALL.md to mark which hosts were actually tested.
- [ ] Write `RELEASE_NOTES.md` (the workflow reads it).
- [ ] `git tag v0.1.0 && git push origin v0.1.0`: Windows-only build, like Stutter.
- [ ] Ask before making the repo public.

## 5. Next features (pick from these)

- [ ] **Oversampling** (2x/4x) for the Drive stage: heavy Hard/Fold drive aliases now.
- [ ] **Tempo-synced** Attack/Body times (1/64 … 1/4) as an option next to ms.
- [ ] **Drag the stage boundaries** directly on the frozen display.
- [ ] **Band solo/listen** to set the crossovers by ear.
- [ ] **Velocity** (MIDI) or hit strength scaling the stage amounts.
- [ ] Detector **high-pass/focus** so kick bleed doesn't trigger on overheads.
- [ ] Fix the Bands dry-path phasing at Mix < 100% (send dry through the crossover's
      allpass too).
