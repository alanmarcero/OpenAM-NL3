# OpenAM-NL3 Clean-Room DSP Architecture

`OpenAM-NL3` implements the Clavia Nord Lead 3 (OS v1.20) single-slot 24-voice synthesis architecture in clean-room C++17 (`dsp/`), separating documented hardware rules, corpus-verified constants, and unmeasured DSP estimates transparently.

## 1. Signal Flow & Voice Pool

```
MIDI / Arpeggiator (Main + Sub-Arp + 16-Step Mask)
  -> Logical Voice Allocator (24 logical notes; Mono-before-Chord/Stack & Poly Legato/Glide)
    -> Chord Memory / Stack + NL2 Unison Expansion (up to 24 true voices/note, 576-voice static pool)
      -> Per-Voice Pipeline (Standard 1x or HQ 2x 15-tap FIR oversampling):
           Dual Oscillators (6 waves, Hard Sync, Synced Noise, Dual Sine 2/4-op FM)
           -> OscMod (FM / DFM / RM / FILT pre-mix; DM / DIST post-mix) & OscMix / Noise3
           -> Filter (6 Single + 6 Multi ZDF modes, Osc2Byp / Noise3 Only)
           -> Pre-AmpEnv LFO 1 AMP -> Amp Env -> Output Level -> Stack Gain -> DC Blocker -> Pan
    -> Post-Voice NL3 UNISON (5-virtual-voice 2L / 1C / 2R stereo ensemble, zero voice cost)
  -> Slot Volume (CC 7), Pan (CC 10), Master Level & Soft Safety Ceiling (< 0 dBFS)
```

## 2. Documented & Corpus-Verified Behaviors

- **Oscillators & 2/4-Op FM (`Nl3Osc.h`, `Nl3Tables.h`):**
  - 6 waveforms (`Saw`, `Pulse 50%->1%`, `Triangle` symmetric peak clip, `Sine` 1-op self-feedback, `Noise` [Osc 1 12 dB LPF; Osc 2 resonant continuous LP/BP/HP SVF], `Dual Sine`).
  - Dual Sine additive uses `2:1` on Osc 1; Dual Sine FM drops Sine 1B to `1:1`; external `FM`/`DFM` modulates Sine 1A only (covering all 7 Manual p. 74 2-op/4-op topologies).
  - Exact fixed-point bucket quantizers `((v * N) >> 7) + min` for Dual Sine Carrier (`-1..+9` st / `0..9` partials with `51->3` vs `52->4` boundary) and Modulator (`-19..+99` st / `-16..+94` 128-entry partial LUT).
  - `KBT OFF Hz` (`osc2_kbt_off = 1`) sets Osc 2 to fixed frequency `8.66 Hz–12.5 kHz`.
  - `FM` (through-zero Linear FM with constant Hz deviation), `DFM` (DX7-style pitch-invariant Phase Modulation with zero DC pitch drift), `RM` (continuous AM `0..64` -> balanced RM `64..127`), `FILT` (audio-rate linear symmetrical Filter FM), `DM` (post-mix hidden keyboard-tracking osc at `note + (oscmod - 64)` st into clip), `DIST` (post-mix overdrive).
  - `Noise3` replaces only Osc 2 in `Osc Mix` while preserving Osc 2 FM; `Osc2Byp / Noise3 Only` routes Osc 2 around the filter when `Noise3=0`, and routes both Osc 1 & 2 around the filter (filtering ONLY `Noise3`) when `Noise3=1`.
- **Filters (`Nl3Filter.h`):**
  - 6 Single modes (`LP 6/12/24`, `HP 6/12/24`, `BP` with **`6 dB` Parametric Peaking EQ**, `BR` fixed 12+12 dB Notch, `CLASSIC` non-linear 12–24 dB ladder with `1/(1+k)` thinning, `DIST LP` 12 dB LP with in-loop overdrive morphable via Morph Slot 23).
  - 6 Multi modes (`LP-BP Par`, `LP-HP Par`, `HP-LP Ser` silencing when `F1 > F2`, `BP-BP Par`, `Multi Peak` 3×180° allpass with feedback, `Multi Notch` 3×180° allpass with feed-forward + feedback).
  - `KB Track` tracks `Frequency1` 1:1 from `C2` (MIDI 36); `Filter Env Invert` stays unipolar positive `f + A*(1 - env)`.
- **Modulation & 4×26 Morphing (`Nl3Mod.h`):**
  - LFO 1 & 2 rate `523.25113 * 2^((v - 127) / 9.0)` (`33.82 s` to `523.25 Hz`), downward Saw, triple-peak Special wave, exact Manual p. 48 polarity table (unipolar `+` on Filter/Shape/OscMod/Res, downward `+1..-1` ring-mod on LFO1 `AMP`, bipolar LFO2 `PAN` even in Env mode).
  - Mod Env exact Manual p. 52 polarity table (`OSC + A/R` attacks from `-A`/`+A` into `0` held pitch), concave-upward Exponential Attack on all 3 envelopes, pitch modulation anchor `amt=58` = `12.0` semitones.
  - 4 Morph Groups (`Wheel`, `Aftertouch / Expression`, `Velocity`, `Keyboard` unclamped `(note - 36)/48.0`) combine via sum-before-clamp with mode-dependent routing across slots `7, 8, 11, 12, 23`.
- **Dual Unison, Zero-Penalty Stack, Chord Memory & Arp (`Nl3Engine.cpp`, `Nl3Arp.h`):**
  - **`NL3 UNISON`:** Authentic zero-voice-cost 5-virtual-voice (2L/1C/2R) stereo ensemble with subtle non-zero stereo floor at `detune=0` and constant-RMS compensation.
  - **`NL2 UNISON` + `STACK 1–24`:** True independent multi-voice stacking (`1..24` per note) with center-clustered `Detune`, pitch-balanced symmetric `Spread`, uniform initial phase spread, `1/sqrt(N)` gain compensation, and zero reduction of the 24-note polyphony limit (576 pre-allocated voices).
  - **Mono-before-Chord/Stack:** Mono key priority (`0=Last`, `1=Lo`, `2=Hi`) executes before Chord/Stack expansion so stacked mono patches glide and release cleanly.
  - **Arpeggiator:** Main Arp (`1–4` oct), sliding-window Sub-Arp (`Up/Down/Up&Down/Random/Still`, `1–8` notes), and polymetric 16-step `Arp Mask` (muted steps silence triggers while still advancing the note cursor).

## 3. Estimated Curves (`// estimate:` in Code)

Where Clavia did not publish internal lookup tables, clean-room curves calibrated to documented endpoints and corpus anchors are tagged `// estimate:` in `dsp/`:
- FM/DFM peak modulation index (`~4*PI` rad) and LFM/Filter FM peak Hz deviation (`8 kHz` / `6 kHz`).
- Hard Sync slave ceiling (`+48` semitones) and Sine self-feedback ceiling (`1.45` rad).
- Envelope time interpolation between the 8 silkscreen tick marks (`0.5 ms..45 s`), sustain dB taper, and pitch modulation ceiling above `amt=58` (`60` semitones at `127`).
- `CLASSIC` / `DIST LP` / `DM` / `DIST` nonlinear saturation curves and Multi Peak/Notch spread ratio (`1.12x..4.2x`).
- `NL3 UNISON` ensemble delay times/LFO rates and `NL2 UNISON` supersaw detune curve (`0..75` cents).
- Constant-rate Glide seconds/octave curve (`1 ms..6 s/oct`) and Arpeggiator gate duty cycle (`60%`).
