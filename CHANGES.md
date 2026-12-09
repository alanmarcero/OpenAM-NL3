# Changelog

All notable changes to **OpenAM-NL3** are documented in this file.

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
