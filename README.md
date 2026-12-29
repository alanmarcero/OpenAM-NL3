# OpenAM-NL3

Clean-room JUCE 8 virtual-analog, deep-FM, and morphing synthesizer plugin (VST3, AU, CLAP, LV2, and Standalone) modeled on the Lead 3 / Rack 3 (OS v1.20) single-slot Program architecture. It comes pre-loaded with 256 factory programs from Alan Marcero's patch banks and requires no proprietary firmware or ROM dumps.

Independent clean-room project: unaffiliated with and unendorsed by the original hardware manufacturer.

> **OpenAM-NL3 vs. OpenAM-NL3-HW:** `OpenAM-NL3` is a low-CPU clean-room C++ synthesizer with pre-loaded patches, a 576-voice polyphonic unison pool (`NL3 UNISON` + 1-24 voice `UNISON STACK` with `Spread` and `ANALOG` Unison Model control), 220 host-automatable parameters, and no ROM requirement, while its sibling [OpenAM-NL3-HW](https://github.com/alanmarcero/OpenAM-NL3-HW) runs original OS v1.20 firmware on emulated MC68331 + 6x DSP56362 silicon for maximum hardware sound accuracy. See [OpenAM-NL3 vs. OpenAM-NL3-HW](#openam-nl3-vs-openam-nl3-hw) below for the full 778-case hardware benchmark and DAW performance breakdown.

![OpenAM-NL3 front panel](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Features

- Dual oscillators supporting Saw, Pulse/PWM, Triangle, Sine with self-feedback, Filtered Noise (128 deterministic seeds), and Dual Sine 2-op/4-op FM across all 7 Dual Sine topologies, plus Osc Sync, Synced Noise, `Partial No.`, `KBT Off Hz`, Linear FM (`FM`), Differential/Phase Modulation FM (`DFM`), Filter FM (`FILT`), Distortion (`DIST`), Distortion Modulation (`DM`), continuous AM-to-RM (`RM`), and `Noise3`.
- Six single filters (`LP`, `HP`, `BP` 6 dB Peak EQ, `BR`, `Classic` 24 dB ladder, `Dist LP`) and six multi-filters (`HP-LP` series, `LP+HP`, `LP+BP`, `BP+BP` parallel, `Peak3`, `Notch`) with 6/12/24 dB slopes, keyboard tracking, Osc 2 bypass, and `Noise3` filter routing.
- Four independent Morph groups (`Velocity`, `Keyboard`, `Aftertouch / Ctrl Pedal`, `Wheel`) mapped across 26 mode-multiplexed destinations with sum-before-clamp evaluation, live 15-LED ring tracking, Morph Assign span editing, Monitor/Copy/Paste, and full 4x26 matrix editing in `EDIT View 2`.
- Dual Unison and Chord Memory: `NL3 UNISON` provides the 5-virtual-voice true-stereo allpass-diffused ensemble with zero voice cost, while `UNISON STACK` (`NL2 1-24`) stacks 1 to 24 voices per note with independent detune, uncorrelated oscillator phases, and stereo spread across a pre-allocated 576-voice pool (24 logical notes x 24 stacked voices) with no polyphony loss. Both unison modes can run together, alongside learnable Chord Memory (up to 24 voices) with a clickable 2-octave editor in `EDIT View 3`.
- Front-panel `ANALOG` Unison button (and **Extended Settings → Tuning & Voice → Unison Model**): left-click cycles **Analog (60% detune)**, **Analog (full detune)**, and **Classic** (right-click opens the Model, Body, and Vintage menu). On **UNISON STACK** with four or more voices, **Unison Vintage** varies tuning, cutoff, and gain, and **Unison Body** steadies the fundamental in suitable subtractive patches. The **NL3 UNISON** stereo ensemble stays independent. **Analog (60% detune)** is the default for new instances, while legacy sessions without a saved unison model recall **Classic**.
- Arpeggiator with direction, octave, and clock-sync modes, 1-8 note sliding-window Sub-Arp, and clickable 16-step variable-length Mask grid.
- Two-page hardware panel (`1840 x 990` native, `1840 x 770` with the keyboard hidden, `0.75x` default window): FRONT provides 26 encoders with 15-LED rings, a 2x16 backlit dot-matrix LCD, and a 3-digit 7-segment Pitch display; EDIT exposes all 220 host-automatable parameters across three views with right-click `Lock Param`, MIDI CC Learn/Map, and typed value entry. ADSR and Mod Env releases taper asymptotically through `-96 dB` to zero.
- Playable 49-key keyboard (`C2-C6`) with a Pitch Stick and Mod Wheel. The click position on a key sets the velocity (44-127).
- Quality modes: `Standard 1x` (~10.9% single-core RTF for 24 voices at 48 kHz) and `HQ 2x` oversampling (~17.8% single-core RTF).

## Screenshots

FRONT panel with Morph Assign, Dual Unison, Arpeggiator, and Chord Memory lit:

![OpenAM-NL3 lit front panel](docs/screenshots/lit.png)

Default `0.75x` window size (`1380 x 793`, including the toolbar):

![OpenAM-NL3 default 0.75x window](docs/screenshots/window075.png)

EDIT View 1 (Oscillators, Filter, Amplifier):

![OpenAM-NL3 EDIT View 1](docs/screenshots/edit.png)

EDIT View 2 (LFOs, Mod Env, 4x26 Morph Matrix):

![OpenAM-NL3 EDIT View 2](docs/screenshots/edit2.png)

EDIT View 3 (Voice, Arpeggiator, Chord Memory, Global):

![OpenAM-NL3 EDIT View 3](docs/screenshots/edit3.png)

See [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md) for gallery details.

## Formats and installation

Install automatically with [OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest), or download an archive from [Releases](https://github.com/alanmarcero/OpenAM-NL3/releases/latest) and copy the plugin bundle to your system folder:

| Platform | Formats | Standard plugin location |
|---|---|---|
| Windows | VST3, CLAP, Standalone | `C:\Program Files\Common Files\VST3\` |
| macOS | VST3, AU, CLAP, Standalone | `~/Library/Audio/Plug-Ins/VST3/` and `~/Library/Audio/Plug-Ins/Components/` |
| Linux | VST3, LV2, CLAP, Standalone | `~/.vst3/` and `~/.lv2/` |

User `.oamnl3`, `.syx`, and `.mid` programs load from `Documents/OpenAM-NL3/Programs`.

## Presets, SysEx, and MIDI

- Ships with 256 pre-loaded programs compiled into the binary: `Bank 1: NL3 rev3` (`presets/Alan_M_NL3_rev3.syx`, `1:001-1:128`) and `Bank 2: NL2 for NL3` (`presets/Alan_M_NL2_for_NL3.syx`, `2:001-2:128`).
- Reads and writes bit-exact 261-byte native OS v1.20 `.syx` Program dumps and reads `.mid` Program dumps (verified against 2,272 hardware dumps with 0 byte mismatches), plus `.oamnl3` plugin presets with sidecar `.syx` export, live SysEx receive, and `.syx`/`.mid`/`.zip` folder import.
- Implements all 95 hardware MIDI CCs from the OS v1.20 MIDI chart (including the 12-state `CC 44` filter type mapping), verified by `midi_tests`.

## OpenAM-NL3 vs. OpenAM-NL3-HW

Both plugins model the Lead 3 (OS v1.20) and ship with the same 256 programs (`Bank 1: NL3 rev3` and `Bank 2: NL2 for NL3`), but they make opposite engineering tradeoffs: **`OpenAM-NL3` wins on DAW CPU efficiency, polyphonic unison stacking, host automation, and zero-ROM convenience**, while **[OpenAM-NL3-HW](https://github.com/alanmarcero/OpenAM-NL3-HW) wins on hardware sound accuracy**.

### Architecture, CPU, and DAW workflow

| Dimension | `OpenAM-NL3` (`v0.3.8`, Clean-Room Engine) | `OpenAM-NL3-HW` (`v1.4.9`, Hardware Emulator) |
|---|---|---|
| Synthesis engine | Clean-room C++17 floating-point VA / 4-op FM engine (`Standard 1x` and `HQ 2x` oversampling), calibrated against physical OS v1.20 hardware | Unmodified OS v1.20 firmware running on emulated `MC68331` (25.17 MHz) + 6x `DSP56362` (24-bit fixed-point / 56-bit MAC) + ESAI TDM + 18-bit DAC stage |
| Firmware ROM required | No (all 256 Alan Marcero programs work out of the box) | Yes (user-supplied `Lead 3 OS v1.20` image; silent until loaded) |
| 64-sample ASIO CPU (48 kHz, 1.33 ms budget) | `< 0.1%` idle (`0.87 ms/s`), `~3.7%` 6-note Bank 1 average (`HQ 2x`), `~10.9%` (`1x`) / `~17.8%` (`HQ 2x`) at 24 voices | `67.1%` idle (`DSP0` + `MC68331` stay live for `HV=$3C` polling), `75.4%` mean / `90.0%` P99 at 24 voices via lock-free multi-core `SharedDspPool` |
| Polyphony and Unison Stacking | 576-voice pool (`24 logical notes x 24 stacked voices`) with zero polyphony loss, per-voice filter/FM/drive stacking, stereo `Spread`, and `ANALOG` Unison Model (`60%` / `Full` / `Classic` + Body/Vintage) | 24 hardware voices across 6 DSPs (true voice stacking divides note polyphony, matching hardware) + optional post-DAC stereo Analog Unison |
| Multitimbrality and outputs | Single-slot Program architecture, single stereo output | 4-slot Performance architecture (`Slots A-D`), `Out A/B (Main)` + `Out C/D (Aux)` stereo buses, 704 KB Flash persistence |
| Host automation and visual editing | All 220 parameters (116 core + `4 x 26` Morph matrix) directly host-automatable with sample-accurate response across 3 visual `EDIT` views | 37 host parameters (20 synthesis CCs streamed over emulated 31.25-kbps UART; deep editing via hardware encoders + HD44780 LCD, plus Silicon Hardware Inspector) |

### Voice budget and stacking

`OpenAM-NL3-HW` runs the unmodified OS v1.20 voice allocator across 6 emulated DSP56362 chips (4 voices per DSP = 24 hardware voices total):

- True hardware stacking (`Shift + Stack` / Chord Memory or layering Performance `Slots A-D`) draws from that 24-voice pool. A 4-voice stack uses 4 DSP voices per key, giving 6 simultaneous stacked notes total (holding 1 stacked key uses 4 voices and leaves 20 voices, or 5 more stacked keys, before voice stealing).
- Front-panel `Unison` adds the Lead 3's native 5 detuned virtual voices per note (2L / 1C / 2R) with zero extra voice cost, keeping full 24-note polyphony.
- Post-DAC `Analog Unison` (`2-12` voices) processes the stereo output after the DAC stage, also leaving all 24 hardware voices available.

`OpenAM-NL3` separates note polyphony from per-note voice stacking with a pre-allocated 576-voice pool (`24 logical notes x 24 stacked voices`), so a 4-voice (or 24-voice) true per-voice oscillator/filter/FM stack still plays up to 24 simultaneous notes, and can run together with the zero-voice-cost `NL3 UNISON` ensemble.

### Physical hardware A/B benchmark (778 cases across 9 suites)

Both plugins were measured against 44.1 kHz / 24-bit captures of a physical Lead 3 running OS v1.20 (`CC 16` front-panel Unison chorus forced off everywhere so deterministic synthesis and true `1-24` voice `Chord Memory / Stack` are compared cleanly). The `0-100` match score combines spectral RMSE, STFT log-spectral distance, amplitude envelope RMSE, relative level, spectral centroid, and pitch tracking (free-running oscillator and LFO phases across separate takes naturally bound multi-oscillator patch scores below `100`):

| Hardware Benchmark Suite | Cases | `OpenAM-NL3` (`v0.3.8`) Mean / Median (`>=70` / `<50`) | `OpenAM-NL3-HW` (`v1.4.9`) Mean / Median (`>=70` / `<50`) | Key takeaway |
|---|---:|---:|---:|---|
| `nl3_filters` (all 12 modes, `Classic`, `Dist LP`, `Multi`, `KBT`) | 93 | 48.4 / 46.3 (`25` / `53`) | **89.9 / 91.1** (`87` / `0`) | `NL3-HW` matches every 24-bit fixed-point filter topology (`0.00-0.03 dB` band bias, `0` cases `< 50`); clean-room diverges at high-resonance self-oscillation, `Dist LP` high-Q drive, `Multi Notch`, and `KBT` extremes. |
| `nl3_osc_sync_fm` (Hard Sync, Synced Noise, 2/4-op FM, 6 `OscMod` modes) | 86 | 46.2 / 39.8 (`19` / `53`) | **82.4 / 89.1** (`68` / `8`) | `NL3-HW` executes exact DSP56362 4-op FM feedback, Hard Sync harmonics, `OscMod DM`, `DIST`, and Filter FM; nonlinear/FM edge cases remain C++ approximations in clean-room. |
| `nl3_lfo_morph_ctrl` (LFOs, `4x26` Morphs, Pitch Bend, Vibrato) | 49 | 62.3 / 60.7 (`21` / `14`) | **91.9 / 95.9** (`45` / `1`) | Near-1:1 controller, LFO, and Morph tracking on `NL3-HW`. |
| `nl3_envs_amp` (Amp/Filter/Mod envelopes, level, linear pan) | 63 | 68.5 / 79.6 (`41` / `11`) | **88.3 / 91.1** (`61` / `1`) | Clean-room degree-8 `-40 dB` ADSR closely tracks typical envelopes (`79.6` median); `NL3-HW` runs native `4096 Hz` PIT curves. |
| `nl3_osc_waves` (all 6 waveforms, `Shape`, `Partial`, `KBT Off`, `Mix`) | 115 | 62.2 / 67.8 (`55` / `31`) | **81.6 / 90.6** (`83` / `8`) | Solid core waveform parity on clean-room; native DSP56362 wavetables and noise filters on `NL3-HW`. |
| `nl3_voice_glide_arp` (Mono/Poly Legato, Glide, Sub-Arp, 16-step Mask) | 41 | 61.9 / 64.9 (`17` / `13`) | **79.5 / 83.3** (`34` / `3`) | Calibrated exponential Glide/Arp curves and LSB-first Mask on clean-room; firmware-exact voice allocation and Arp timing on `NL3-HW`. |
| `nl3_true_stack` (true `1-24` voice `Chord Memory / Stack`, `CC 16 = 0`) | 55 | 58.5 / 58.2 (`7` / `9`) | **62.1 / 62.2** (`10` / `6`) | Closest suite: cross-take multi-voice phase beating limits raw waveform correlation on both, and `16-24` stacked voice levels match within `+/-0.23 dB`. |
| `Bank 1: NL3 rev3` (all 128 programs) | 128 | 53.5 / 53.8 (`22` / `50`) | **68.7 / 68.7** (`59` / `12`) | Complex 4-op FM, `Dist LP`, `Multi Peak/Notch`, Hard Sync, and Morph showcase patches strongly favor `NL3-HW`. |
| `Bank 2: NL2 for NL3` (all 128 programs) | 128 | 61.5 / 62.9 (`40` / `29`) | **71.4 / 73.2** (`76` / `10`) | Subtractive virtual-analog, trance, and acid patches play much closer on clean-room while `NL3-HW` retains a ~10-point lead. |

### Which plugin to choose

- **Use `OpenAM-NL3` when DAW performance, polyphonic unison, and automation come first:** When you want a dozen live instances idling near `0%` CPU (`~11-18%` at 24 voices), huge 8-24x `UNISON STACK` supersaw chords across 576 voices without losing note polyphony, direct host automation across all 220 parameters and 3 dedicated `EDIT` pages, or turnkey installation with no ROM files.
- **Use [OpenAM-NL3-HW](https://github.com/alanmarcero/OpenAM-NL3-HW) when sound accuracy comes first:** If you have the Lead 3 OS v1.20 ROM and want the exact 24-bit fixed-point character of the hardware (especially 4-op Dual Sine FM, Hard Sync, `Dist LP`, `Multi Peak/Notch` vocal/phaser filters, complex Morph patches, or 4-slot Performance layering), `OpenAM-NL3-HW` is effectively a physical Lead 3 inside your DAW. In low-latency 64-sample projects, run 1-2 live instances or freeze/bounce tracks (or use `>= 128`-sample buffers) to accommodate its `67-75%` real-time DSP load.

## Measured, documented, and estimated

Because OpenAM-NL3 is a clean-room implementation without proprietary ROM extraction, the table below lists what comes from documentation and patch data versus engineering estimates:

| Subsystem | Status | Source / notes |
|---|---|---|
| 261-byte Program SysEx / `.mid` bit packing and checksum | Documented and measured | Verified bit-exact across 2,272 real OS v1.20 `.syx`/`.mid` dumps (0 byte mismatches). |
| 95 hardware MIDI CC map (including 12-state `CC 44`) | Documented | OS v1.20 MIDI Implementation Chart; all 95 CCs verified in `midi_tests`. |
| Dual Sine FM 7 topologies, Partial/Semitone tables, `DFM` vs `LFM`, `AM->RM` 2:1 | Documented | OS v1.20 Manual pp. 69-77; verified analytically in `engine_tests`. |
| 4x26 Morph sum-before-clamp and mode-multiplexed targets | Documented | OS v1.20 Manual pp. 29-31; verified in `engine_tests`. |
| LFO polarity, Mod Env A/D & A/R polarity, Sliding-Window Sub-Arp, Mask | Documented | OS v1.20 Manual pp. 42-52, 97-102, 130-131; verified in `engine_tests`. |
| `NL3 UNISON` 5-virtual-voice ensemble, `UNISON STACK`, and 1-24 `Chord Memory / Stack` | Documented and hardware-calibrated | `Chord Memory / Stack` 1-24 voice detune ratios and `N^-0.4` voice gain calibrated against physical OS v1.20 hardware; expanded `UNISON STACK` supersaw detune spread modeled clean-room. |
| Filter cutoff, resonance, and saturation (`24 dB LP`, `Classic`, `Dist LP`, `DIST`/`DM`) | Hardware-calibrated | Cutoff (`12.98 Hz - 19.91 kHz`), ZDF SVF / 4-pole ladder resonance, post-SVF `Dist LP` overdrive, `DIST` rail clipper, and `DM` duty-cycle comparator calibrated across 778 hardware test cases and 256 programs. |
| Envelope times (`0.5 ms - 45 s`), LFO rate (`9.0` steps/oct), pitch mod (`amt^3 / 16384`), Glide & Arp | Hardware-calibrated | Degree-8 `-40 dB` ADSR curve, linear Filter Env sustain/velocity, exponential LFO/Glide/Arp rates, `90%` Arp gate, and LSB-first 16-step Arp Mask calibrated against OS v1.20 hardware. |
| `Noise` 128-seed PRNG, `16 kHz` Synced Noise, and 3-step `LP`/`BP`/`HP` `Osc 2` noise SVF | Hardware-calibrated | 3-step `Osc 2` noise tap selector, SVF cutoff scaling, and `16 kHz` Synced Noise formant clocking calibrated against OS v1.20 hardware. |

## Building from source

Requires CMake 3.22+ and a C11/C++17 compiler (macOS 11.0+ `arm64`, Windows, or Linux). Formats default to VST3, CLAP, and Standalone, plus AU on macOS and LV2 on Linux. JUCE 8.0.9 is fetched from GitHub unless `-DOPENAMNL3_JUCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENAMNL3_JUCE_DIR=/path/to/JUCE
cmake --build build --config Release
```

Outputs are written under `build/OpenAMNL3_artefacts/Release/` (`VST3/OpenAM-NL3.vst3`, `CLAP/OpenAM-NL3.clap`, `AU/OpenAM-NL3.component` on macOS, `LV2/OpenAM-NL3.lv2` on Linux, and `Standalone/OpenAM-NL3`). Pass `-DOPENAMNL3_SNAPSHOT=ON` to also build the deterministic UI verifier `OpenAMNL3Shot`.

Standalone unit tests (no JUCE required):

```bash
cmake -S tests -B build-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests
./build-tests/sysex_tests
./build-tests/midi_tests
./build-tests/engine_tests
```

## Documentation

- [docs/SYSEX.md](docs/SYSEX.md): 261-byte Program dump layout and codec notes
- [docs/ENGINE.md](docs/ENGINE.md): clean-room DSP engine, FM topologies, Dual Unison, and Morph architecture
- [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md): gallery of FRONT and EDIT Views 1-3
- [CHANGES.md](CHANGES.md): release history

## License

Distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Bundled UI fonts under `fonts/` are licensed under the SIL Open Font License 1.1 (`fonts/OFL-*.txt`).
