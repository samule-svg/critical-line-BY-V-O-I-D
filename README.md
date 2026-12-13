# Critical Line by V.O.I.D: mastering plugin for FL Studio

*(Formerly Summit Master. FL Studio projects that used it open with Critical Line: its plugin ID is unchanged.)*

| Master | Drums | Contours |
|---|---|---|
| ![Master page](docs/previews/critical_line_master_page.png) | ![Drums page](docs/previews/critical_line_drums_page.png) | ![Contours page](docs/previews/critical_line_contours_page.png) |

*Screenshots of the running plugin, rendered by the plugin tests (`tests/PluginHostTests.cpp`).*

A complete mastering chain in one VST3 (and AU on macOS), built with JUCE 8. Three pages: **MASTER**, **DRUMS** and **CONTOURS**.

```
Input → EQ → Drum Bands → 808 → Punch → Glue Compressor → Saturation → Drum Clip → Stereo Width → True-Peak Limiter → Output
                                                                        + LUFS / true-peak / correlation metering
                                                                        → Monitor EQ (contours page, listening only)
```

## Features

| Section | What it does |
|---|---|
| **Input** | ±24 dB gain staging |
| **EQ** | 24 dB/oct low cut (Off–300 Hz), low shelf, mid bell (Q 0.1–10), high shelf. 64-bit filter state, smoothed parameter changes, live response curve |
| **Glue compressor** | Stereo-linked, soft knee, attack/release, makeup, **parallel mix**, sidechain high-pass so the kick doesn't pump the mix |
| **Saturate** | Tape-style tanh, 4× linear-phase oversampling, flat to ~20 kHz, level-compensated drive, dry/wet mix (latency-aligned) |
| **Stereo** | Width 0–200 % (M/S) and **mono bass** below a chosen frequency (Linkwitz-Riley side high-pass) |
| **Limiter** | Look-ahead (1.5 ms) brickwall with **8× oversampled true-peak detection**, gain, ceiling (dBTP), release |
| **Output** | Trim (−12…0 dB, can't push above the ceiling) |
| **Meters** | In/out peak, comp and limiter gain reduction, **LUFS integrated / short-term / momentary** (ITU-R BS.1770-4 / EBU R128), true-peak max, stereo correlation |

### DRUMS page

The plugin sits on your full mix, so it can't pull out the individual drum tracks. It does what mastering engineers do instead: it splits the mix into three frequency bands where each part of the kit lives, and reshapes the drum hits in each one.

| Section | What it does |
|---|---|
| **Drum Bands** | Crossover with two split points: *Kick / Snare* (40–400 Hz) and *Snare / Hats* (1–12 kHz). Linkwitz-Riley 24 dB/oct, phase-matched, so at neutral the bands add back to a flat response. A live display shows the bands, their gains and the transient activity |
| **Kick / Snare-Body / Hats-Air** | Per band: **Attack** (−100…+100 %: sharper or softer hits), **Sustain** (−100…+100 %: longer or tighter tails), **Gain** (±12 dB) and **SOLO** to hear the band on its own. A bar under each title shows what the transient designer is doing |
| **808** | Mastering for the 808, on the sub band of the mix (below **Freq**, 40–200 Hz; a Linkwitz-Riley crossover that adds back flat). **Mono** removes the stereo difference in that band, so the 808 is solid on club systems and vinyl. **Glue** evens out 808 notes whose level changes with pitch: a slow 3:1 compressor with half its gain reduction given back, slow enough that it can't follow a 40 Hz waveform and distort it. **Harmonics** adds exact 2nd and 3rd harmonics of the 808 (Chebyshev polynomials on the band, normalised by its level), so phones and laptop speakers that can't play the fundamental still show the 808, and the ear rebuilds the missing bass. **Character** goes from the 2nd (a warm octave) to the 3rd (grittier, more present). **Gain** sets the 808 band's level. The meter shows how hard the glue is working |
| **Punch** | Parallel drum compressor (6:1, fast, auto makeup) with threshold, attack, release and mix, for New-York-style thickness |
| **Drum Clip** | 4× oversampled soft clipper before the limiter. It shaves the sharpest drum peaks so the limiter pumps less. Drive and softness controls, plus a meter showing how many dB were clipped |

The drum sections are **off by default**, so the master stays phase-pure until you turn them on. The *Punchy Drums* and *Tight Kick & Snare* presets are good starting points.

### CONTOURS page (Fletcher-Munson / equal-loudness)

The ear's sensitivity changes with level: when you listen quietly, the bass and the extreme top drop away much more than the mids. This page shows that effect and lets you work with it.

| Section | What it does |
|---|---|
| **Equal-loudness contours** | The 20–90 phon contours, with your **listening level** highlighted (solid) and the **reference** level dashed. The mix's live one-third-octave spectrum is drawn on the same dB SPL scale, using the *SPL @ 0 dBFS* calibration |
| **Monitor EQ** | **Compensate:** monitor quietly but hear the tonal balance you'd hear at the reference level. **Simulate:** hear how the master will sound to someone listening at the Listen level. **Match to program** sets Listen from the measured program level |
| **Perceived balance** | How loud each region (sub, bass, low-mid, presence, air) is *perceived*, in phon relative to the mids, at the calibrated level |

**The Monitor EQ is listening-only.** It comes after all the meters, it switches off automatically whenever FL Studio renders (offline export), and the header shows a red **MONITOR EQ ON** pill on every page while it's active. It also reduces its own output level so its boosts can never clip your speakers. If you record the master output in real time (not an export), switch it off first.

**Calibrating (optional, makes the SPL scale meaningful):** play pink noise at −20 dBFS RMS, measure the level at your listening position with an SPL meter (a phone app is fine for this), and set *SPL @ 0 dBFS* to the reading + 20. The default, 103, matches the common 83 dB SPL mixing reference.

Contour data: the **ISO 226:2003** parameter set (α_f, L_U, T_f at the 29 one-third-octave frequencies from 20 Hz to 12.5 kHz) with the standard's formulas. The plugin uses the exact inverse of the forward formula, because the standard's printed inverse has rounded constants. ISO 226:2023 replaced the 2003 edition; its tables aren't freely published, so they aren't used here. The standard is defined for pure tones, but it notes the contours can apply to one-third-octave bands of noise, which is why the analyzer works in one-third-octave bands.

Details that matter in FL Studio:
* **Constant latency**, reported to FL for plugin delay compensation (195 samples ≈ 4.4 ms at 44.1 kHz).
* **FL's bypass is routed to the plugin's own bypass.** It's click-free and stays latency-aligned, so toggling it never shifts timing.
* Every on/off switch crossfades, so nothing clicks when you automate it.
* Integrated LUFS resets automatically each time playback starts, and there's a manual Reset too.
* **40 factory presets** appear in FL's preset menu (see *Presets* below).
* The page you were on is saved with the project. Presets never change the Contours-page settings, since those describe your listening setup rather than the master.
* The window is resizable (drag the corner) and double-clicking a knob resets it.

## Presets

40 starting points. Each one sets the whole chain; the Contours page (your listening setup) is never touched.
The loudness column is what each preset gives a typical unmastered mix that goes in at −18 LUFS (measured
by the plugin's own meter in the tests). Your mix will land somewhere else, so always finish by setting
the Limiter Gain against the Integrated meter.

| Group | Preset | LUFS out | Group | Preset | LUFS out |
|---|---|---|---|---|---|
| Basics | Init (transparent) | −18.6 | Genres | Lo-Fi Chill | −15.2 |
| | Gentle Glue | −15.8 | | R&B Smooth | −14.9 |
| | Loud Modern | −10.1 | | Afrobeats Bounce | −12.7 |
| | Warm Tape | −15.6 | | Jazz Natural | −17.3 |
| | Wide & Clean | −14.7 | | Orchestral Wide | −19.0 |
| Drums | Punchy Drums | −13.5 | | Acoustic Intimate | −17.8 |
| | Tight Kick & Snare | −16.2 | | Ambient Space | −17.3 |
| Genres | Hip-Hop Boom | −10.4 | Targets | Streaming (−14 LUFS) | −14.1 |
| | Trap 808 | −9.4 | | Apple Music (−16) | −16.0 |
| | EDM Festival | −7.3 | | Broadcast (−23) | −23.0 |
| | Techno Warehouse | −10.8 | | Club Loud (−8) | −8.3 |
| | House Groove | −12.5 | | Vinyl Prep (−3 dBTP, mono bass to 300 Hz) | −17.2 |
| | Drum & Bass | −9.9 | Character | Analog Console | −15.8 |
| | Dubstep Weight | −10.3 | | Crystal Air | −15.4 |
| | Pop Radio | −10.7 | Fixes | Muddy Mix Rescue | −16.8 |
| | Rock Anthem | −9.5 | | Harsh Top Tamer | −16.6 |
| | Metal Wall | −11.7 | 808 | 808 Translate | −12.4 |
| Dark trap | Dark Trap | −10.0 | Dark trap | Phonk Night | −11.6 |
| | Distorted 808 Dark | −9.2 | | Rage Underground | −6.3 |
| | Drill Slide | −9.7 | | Midnight Trap | −13.2 |

The four target presets are tested to land within 1 LU of their target on that −18 LUFS mix.
Broadcast also keeps true peak at −2 dBTP or lower (EBU R128 asks for −1).

## Download a ready-built plugin

Every push to `main` builds the plugin on GitHub and publishes it on the repository's **Releases** page
(right-hand side of the repo page), with `Critical-Line-Windows.zip` and `Critical-Line-macOS.zip`. No login
needed, and the downloads never expire. The release only goes up if every test below passes.

Windows: unzip, copy `Critical Line.vst3` to `C:\Program Files\Common Files\VST3`, then in FL Studio go to
Options → Manage plugins → Find installed plugins. No Visual C++ Redistributable needed.

## Building (Windows)

You need **Visual Studio 2022 or newer** with the *Desktop development with C++* workload, **CMake ≥ 3.22**, and **Git**.

1. Double-click `build_windows.bat`. The first build downloads JUCE 8.0.14 automatically, which takes a few minutes. The script also builds and runs the DSP self-tests.
2. Right-click `install_windows.bat` and choose **Run as administrator**. It copies `Critical Line.vst3` into `C:\Program Files\Common Files\VST3\`.
3. In FL Studio, go to **Options → Manage plugins → Find plugins**.
4. Put **Critical Line** in the **last slot of the Master mixer track**.

Using an existing JUCE checkout: `cmake -B build -A x64 -DJUCE_DIR=C:/path/to/JUCE`

## Building (macOS)

```
cmake -B build -G Xcode
cmake --build build --config Release --target CriticalLine_VST3 CriticalLine_AU
```
Copy the results to `~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`.

## Quick mastering workflow

1. Start from **Init**. Set **Input** so the mix peaks around −6 dBFS.
2. Use the **EQ** for broad moves only: ±1–2 dB shelves. Use the low cut at 20–30 Hz to remove rumble.
3. **Glue:** ratio 1.5–2:1, attack 30 ms, release 200–300 ms. Aim for 1–3 dB on the COMP meter.
4. **Saturate** a little (drive 2–6 dB, mix 30–70 %) for density.
5. **Stereo:** turn on mono bass at 100–150 Hz. Width above 120 % is rarely needed.
6. **Drums page (optional):** turn on Drum Bands. Solo each band and set the split points so the kick sits in KICK and the snare crack sits in SNARE. Then add attack where the drums sound flat, cut sustain where they sound boomy, and add a little Punch and Clip.
7. **Limiter:** ceiling at −1.0 dBTP. Raise Gain until **Integrated** reaches your target (around −14 LUFS for streaming). Keep the LIM meter mostly under 3–4 dB.
8. Press **Reset**, then play the whole song through to read its integrated LUFS.

## Project layout

```
Source/dsp/          dependency-free DSP engine (header-only, testable without JUCE)
  DspUtils.h         biquads, smoothers, delays, denormal guard
  Oversampler.h      polyphase FIR up/down-samplers (Kaiser windowed sinc)
  MasterEQ.h, GlueCompressor.h, Saturator.h, StereoWidth.h, TruePeakLimiter.h
  DrumBands.h        3-band crossover + transient designers + solo (drums page)
  Clipper.h          oversampled drum clipper
  EqualLoudness.h    ISO 226 contours, monitor EQ (fitted min-phase filters), 1/3-octave analyzer
  LoudnessMeter.h    BS.1770-4 loudness, true-peak and correlation meters
  MasteringEngine.h  the full chain + latency alignment + bypass
Source/Parameters.h  parameter IDs / ranges / presets
Source/PluginProcessor.*  JUCE AudioProcessor
Source/PluginEditor.*     GUI
tests/test_engine.cpp     313 automated DSP checks (no JUCE needed)
tests/PluginHostTests.cpp whole-plugin and hosted-VST3 tests (JUCE)
```

## Verification

The test suite (`tests/test_engine.cpp`) runs under AddressSanitizer and UBSan, with GCC and Clang, at `-Werror`. It checks:
* EQ response against the analytic curve at 44.1, 48 and 96 kHz.
* Compressor static curve, knee continuity, and steady-state level.
* Saturator dry/wet alignment (null better than −60 dB) and flatness (±0.1 dB to 19.5 kHz).
* Limiter: never exceeds the ceiling, catches an inter-sample-peak torture tone, and is a pure delay below the threshold.
* Loudness meter against the EBU Tech 3341 reference cases at 3 sample rates.
* Whole-chain latency and transparency at 4 sample rates, plus no clicks when any switch toggles.
* A fuzz test with random parameters, random block sizes (including 0 and 4097), and sample rates from 22.05 to 192 kHz.
* 808: the band split adds back flat within 0.02 dB (3 sample rates, 3 split points). Mono removes a sub side signal and leaves stereo above the band alone. The added 2nd and 3rd harmonics land within 0.6 dB of their set level at any input level, with nothing above the 3rd. Glue follows its static curve within 0.6 dB, brings notes 12 dB apart to under 8 dB apart, and adds no distortion to steady 35–90 Hz notes (harmonics < −40 dB). Gain moves only the 808 band.
* Drums: the crossover sums flat within 0.02 dB. Attack ±100 % moves crest factor by +6 / −2.5 dB. Sustain ±100 % moves tail energy by ±5 dB. Steady bass tones under heavy shaping show no ripple distortion (harmonics < −40 dB). Solo outputs exactly the band. The clipper is latency-aligned and actually shaves peaks.
* Contours:
  * The model reads phon = dB SPL at 1 kHz, and phon ↔ SPL round-trips exactly.
  * The monitor EQ fit is within 1.5 dB of the target from 25 Hz to 12.5 kHz at 44.1, 48 and 96 kHz.
  * The fit runs incrementally, about 0.06 ms per audio block, so it's safe at small buffer sizes.
  * The monitor EQ never boosts above 0 dB.
  * An offline render is **bit-identical** to having the monitor EQ off, including when switching to offline mid-stream.
  * The meters are unaffected by the monitor EQ.
  * The analyzer is calibrated within 0.6 dB at every tested band and sample rate.
* A denormal-slowdown check.

The whole-plugin tests (`tests/PluginHostTests.cpp`, about 900 checks) run the real plugin the way a DAW does:
* every parameter's display text reads back when typed in (including "4.11 kHz" and "Off")
* every preset: values inside their knobs' ranges, unique names, and the loudness each one delivers (the targets within 1 LU)
* every sample rate from 22.05 to 192 kHz with block sizes from 1 to 8192: finite, and under the −1 dBTP ceiling with the limiter driven 18 dB
* the reported latency matches where an impulse actually comes out, and the host bypass is that exact delay (bit-identical to the input)
* random automation of every parameter, silence in → silence out, every factory preset
* save/recall of every parameter, the preset and the page, plus a corrupt chunk being ignored
* the editor on every page at three sizes (and the screenshots above)
* then the built `Critical Line.vst3` is loaded through JUCE's VST3 host, the way FL Studio loads it, and checked again

GitHub runs both suites (GCC and Clang, with sanitizers) and fails the build on any compiler warning in the plugin's own code.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCRITICAL_LINE_BUILD_HOST_TESTS=ON
cmake --build build --config Release
build/CriticalLineHostTests_artefacts/Release/CriticalLineHostTests "build/CriticalLine_artefacts/Release/VST3/Critical Line.vst3" screenshot
```

## Known limits

* **True peak:** on program material the output stays at or below the ceiling. Full-band white noise driven very hard can overshoot by ~0.3 dB, because energy right at Nyquist has no well-defined inter-sample peak. Real masters don't contain this.
* **Saturation aliasing:** aliasing is more than 70 dB down at realistic levels. A full-scale 15 kHz sine at +18 dB drive (a torture test) aliases at about −28 dB.
* **Drum clip:** like any oversampled clipper, peaks can land 0.1–1.6 dB above the drive setting after downsampling (less with more softness). The true-peak limiter after it catches this.
* **Drum Bands** works on frequency, not on individual instruments. A bass line in the kick band gets shaped along with the kick, so solo the bands to choose good split points.
* Stereo in/out only. There's no dither; FL Studio's renderer adds it when exporting to 16-bit.
