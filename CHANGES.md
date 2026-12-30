# Changelog

All notable changes to **OpenAM-NL3** are documented in this file.

## 0.4.1
- Added interactive one-click MIDI Learn across all 220 parameters with top-level right-click / Alt-click `MIDI Learn` and `MIDI Unlearn (CC N)` menu items, a pulsing floating editor banner with Esc/click cancel and learned confirmation, live hover-bar parameter display, and host-display dirty notifications.
- Guarded MIDI Learn against DAW channel mode messages (`CC 120-127`) and cleared superseded hardware-chart overrides on newly learned or mapped CCs so learned controls take effect immediately without losing unrelated hardware CC states.

## 0.4.0
- Reduced real-time synthesis and stereo ensemble CPU load by over 2x through ClangCL `-O3` vectorization on Windows, per-oscillator Pulse duty and Sine feedback power-law caching, Noise SVF and Multi-filter normalization reciprocal caching, half-angle Pade `[7/6]` cutoff prewarping, inactive-modulation voice routing fast paths, and combined stereo-weighted Hermite ensemble delay interpolation.

## 0.3.8
- Hardware-calibrated the synthesis engine against physical Lead 3 OS v1.20 hardware across 778 automated test cases and 5 iterative 1:1 passes over all 256 factory programs (`Bank 1: NL3 rev3` and `Bank 2: NL2 for NL3`, with Unison ensemble disabled during calibration):
  - Calibrated filter cutoff (`12.98 Hz - 19.91 kHz`), linear Filter Envelope sustain/velocity modulation, `24 dB LP` and `Classic` ladder resonance curves, `Dist LP` high-resonance post-SVF overdrive, `BP 24 dB` / `HP 24 dB` / `Multi Notch` gain normalization, and `127.0` effective cutoff clamping.
  - Calibrated `OscMod DIST` piecewise exponential saturation, `OscMod DM` duty-cycle comparator, Dual Sine FM / `LFM` / Filter FM depths, free-running oscillator phases, Triangle rail clipping, narrow Pulse width, 3-step `Osc 2 Noise` tap selection (`LP`/`BP`/`HP`), `16 kHz` Synced Noise clocking, and `Dual Sine + KBT Off` modulator tuning.
  - Calibrated true 1-24 voice `Chord Memory / Stack` detune and `N^-0.4` voice gain scaling, `9.0` steps/octave LFO rate, cubic pitch-modulation depth (`amt^3 / 16384`), `-40 dB` ADSR decay/release constants, `CC 10` mono-compatible pan taper, exponential Glide/Arp free-rate curves, `90%` Arp gate length, and LSB-first 16-step Arp Mask SysEx bit ordering.
  - Added 261-byte Program SysEx `setStateInformation` and sample-accurate live MIDI SysEx recall.

## 0.3.7
- Display the plugin version in the bottom-right corner of the hover info bar, clear of hover text and the window resize grip.
- Exclude Python host processes (`python`, `python3*`, `pythonw`) from last-session state persistence.

## 0.3.6
- Widened the `OSC 2` `Modulator` pill under the Pitch 7-segment display so the full label renders without truncation, and fixed LCD/7-segment dirty repaint bounds and EDIT-view knob drag scaling.
- Direct value entry round-trips all 220 parameters (including `C` center input), and resetting to default clears both mapped and hardware-chart MIDI CC overrides.
- Synchronized `Show Tooltips` and Extended Settings on reopen, added two-stage `Esc` search clearing in the Patch Browser, and stopped browser audition notes on close.

## [0.3.5] - 2026-12-25

- Extended Settings Realtime Quality and Offline Render Quality offer Auto (Panel Quality), 1x Low-Latency and 2x High Quality without an unused 4x option, defaulting to Auto and migrating saved version 1 sessions so the panel Quality switch controls 1x and 2x oversampling.

## [0.3.4] - 2026-12-24

- Right-click and Alt-click on a toolbar button or the master volume do nothing. Before, they ran the button, moved the volume to the pointer or reset it to 0 dB.

## [0.3.3] - 2026-12-24

- Changing the MIDI channel filter, MPE, scale lock or pedal polarity while a key is held no longer leaves the note stuck.
- An MPE note-off on the note's own channel ends the note in mono too, and voices moved to a new channel follow that channel's bends.
- When a modulation of the shape, filter 2 or resonance returns to 0, the base value comes back at once instead of up to 15 samples later.
- The DIST low-pass keeps the same level at every sample rate (program 0 was 2.0 dB quieter at 192 kHz).
- The vibrato rate follows the OS v1.20 table.
- The LFO rate shows a period and the envelope sustain shows dB, as the panel does. Switch parameters show their mode names in hosts.
- The Osc 2 pitch LED shows both Dual Sine pitches and the KBT Off value in kHz.
- Shift+RUN opens the Arp edit view.
- Knob and button menus open at the clicked control.
- Master volume and CC 7 and CC 10 changes ramp over 5 ms.
- The plugin has one stereo output. The three slot outputs were always silent, because the instrument has one slot, and AU hosts no longer offer the 4x stereo layout.
- The plugin reports a 135 s tail, which covers the longest finite release and the Post-FX ring, so offline bounces keep the whole tail.
- The SoftClip limiter passes audio below 0.70 of its ceiling unchanged, and the LIM button stays lit only while the limiter is on.
- Switch parameters restore as fully on or off when a session loads.
- Scala files whose description line is empty load.
- Extended Settings no longer shows controls that the engine does not read.
- Standalone crash recovery checks the settings file the app writes, and validators and test hosts no longer write the last-session file.
- The Copy A/B button is wide enough for its "A>B" label in the Windows font.
- The README gives the right window sizes, documents the keyboard, says that .mid program dumps are import only, gives the right Sub-Arp range and manual pages, and names the CLAP format; the Guide names the file types the window accepts.

## [0.3.2] - 2026-12-23

### Added
- Default Unison Model to `Analog (60% detune)` with front-panel `ANALOG` button/LED and Unison Body/Vintage presets; remove manufacturer brand names across UI and docs.

### Fixed
- Taper ADSR and Mod Env releases asymptotically through `-96 dB` to zero.

## [0.3.0] - 2026-12-16

### Added
- Shared OpenAM commercial suite (SuiteToolbar, PatchBrowser, ExtendedSettings, Undo/Redo, A/B Compare, HoverInfoBar, SafetyLimiter, LastSessionState), RT-safe audio queues, CLAP plugin format, and low-latency standalone app.

### Fixed
- Preserve `lockMasterSection` and master output settings across state restore, delete existing temp WAV before overwrite, and fix Linux standalone config directory path.

## [0.2.0] - 2026-12-15

### Added
- **Playable 49-key Fatar keybed (`C2-C6`) & hardware performance cheek:** Extended the front panel (`1840 x 990`, default `0.75x` = `1380 x 743`) with a velocity-sensitive 49-key playable keyboard, QWERTY 2-octave input (`Z-M`, `Q-U`, `Esc` panic), and the staggered dark-slate/Signal-Red left cheek housing the horizontal carved beechwood U-saddle **Pitch Stick** (zero-dead-zone exponential bend curve + spring return) and narrow arched pale-granite **Stone Mod Wheel** (carved V-notch, hold-in-place, live Morph Wheel tracking, double-click reset), remaining playable across both `FRONT` and `EDIT` views.

## [0.1.1] - 2026-12-09

### Fixed
- **Hanging notes:** Eliminated stuck voices across `Mono <-> Poly`, `Arp Run`, `Chord Memory`, `S.Pedal`, and preset switches; split `ArpStepEvent` into separate `offNote`/`onNote` fields; fixed overlapping same-pitch `NoteOn` leaks and Poly Legato slot retargeting; added `(logicalId, age)` voice ownership checks, `CC 120/121/123` handling, `releaseResources()` panic, and audition-note release on editor close.
- **Unison Stack audio quality:** Replaced uniform `k/N` initial phases with uncorrelated SplitMix64 phases per oscillator per stacked voice plus free-running LFO phase randomization and subtle slow per-voice analog drift; upgraded `stackDetuneCents` to center-clustered irrational asymmetric spacing with center-weighted RMS-normalized voice gains and wide concave stereo panning; upgraded classic `NL3 UNISON` ensemble to true-stereo allpass-diffused prime-delay taps.

### Changed
- **Unison Stack UI clarity:** Renamed right unison button to `UNISON STACK` (`NL2 1-24` sub-label; `Ensemble` under `NL3 UNISON`) with `Detune` cross-feed bracket; turning `Stack` above `1` automatically enables `UNISON STACK` (dialing to `1` turns it off); clicking `UNISON STACK` from `1` bumps `Stack` to `4`; dimmed `Stack`/`Spread` knob pointers when bypassed; routed front-panel `Detune` directly to stack detune whenever `UNISON STACK` is active.

## [0.1.0] - 2026-12-08

### Added
- Clean-room single-slot 24-voice NL3 OS v1.20 DSP engine (`dsp/`):
  - Dual oscillators with Saw, Pulse/PWM, Triangle, Sine self-feedback, 128-seed Filtered Noise, Dual Sine 2-op/4-op FM (all 7 topologies), Osc Sync, Synced Noise, `Partial No.`, and `KBT Off Hz`.
  - Complete Osc Mod engine (`DM`, `DIST`, `FILT` Filter FM, Linear `FM`, Differential `DFM`, continuous AM-to-RM `RM`) and `Noise3`.
  - 6 Single Filters (`LP`, `HP`, `BP` 6 dB Peak EQ, `BR`, `Classic` 24 dB ladder, `Dist LP`) and 6 Multi Filters (`HP-LP`, `LP+HP`, `LP+BP`, `BP+BP`, `Peak3`, `Notch`).
  - LFO 1 & 2 (6 waveforms, clock sync, Env/KB Sync, Mono), Mod Env (A/D Repeat & A/R), Amp & Filter ADSR envelopes with concave-up `Exp Atk`, and full `4 x 26` sum-before-clamp Morph engine.
  - Dual Unison (`NL3 UNISON` 5-virtual-voice stereo ensemble + `NL2 UNISON` true 1-24 voice stack & spread with zero polyphony loss across a 576-voice pre-allocated pool) and authentic `Chord Memory / Stack` learn.
  - Arpeggiator, Sliding-Window Sub-Arp, and 16-step Polymetric Mask.
  - `Standard 1x` and `HQ 2x` oversampling quality modes.
- Bit-exact 261-byte native `.syx` and `.mid` Program codec verified across 2,272 real dumps.
- Complete 95-CC hardware MIDI mapper including 12-state `CC 44` filter type mapping.
- 256 embedded factory Programs (`Bank 1: NL3 rev3` and `Bank 2: NL2 for NL3`), live SysEx receive, `.oamnl3` preset I/O, and sibling `.syx` export.
- Studio-grade 2-page hardware UI (`1840 x 768`, default `0.75x` window) with 26 x 15-LED ring encoders, live Morph Assign spans, backlit 2x16 dot-matrix LCD, 3-digit 7-segment Pitch display, and 3-view `EDIT` editor exposing all 220 parameters.
- Automated unit suites (`sysex_tests`, `midi_tests`, `engine_tests`) and deterministic headless UI verifier (`OpenAMNL3Shot`).
