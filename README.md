# Twin Cam Chorus

A model of the **Ibanez TC10 Twin Cam Chorus** pedal, built from its schematic, as a
**Windows VST3 plugin and standalone app** (JUCE 9). Mono in, stereo out.

Independent project, not affiliated with or endorsed by Ibanez; that name only describes what
the sound is based on. The artwork follows the pedal's look (blue case, grey-green knobs, black
name plate and rubber pad). The pad is left without the maker's script logo.

## Build with GitHub

1. Create a **new** GitHub repository.
2. **Add file > Upload files**: select every file in this folder except `.github`, and commit.
3. **Add file > Create new file**, name it `.github/workflows/build.yml`, paste in that file's
   contents, and commit.
4. In **Actions**, open the newest green "Build Windows plugin" run and download
   `TwinCamChorus-Windows`.

Copy `Twin Cam Chorus.vst3` to `C:\Program Files\Common Files\VST3\`, or run the standalone
`Twin Cam Chorus.exe`. In the standalone, choose your interface (ASIO if available) under
**Options > Audio/MIDI Settings** and untick **Mute audio input**.

## Controls

On the pedal:

| Control | What it does |
|---|---|
| Speed A, Width A | First LFO: rate (0.75 to 8.3 Hz) and how far it pushes the clock |
| Speed B, Width B | Second LFO: 2.56 times slower (0.3 to 3.3 Hz). The two LFOs add in the clock generator, so the sweep never repeats quickly |
| Pad | Footswitch: effect on, or true bypass. The red LED shows it |

Added:

| Control | What it does |
|---|---|
| Mix | 50 % is the pedal's own wet : dry balance, at the same loudness as bypass (there is no volume knob). 0 % dry, 100 % wet only |
| Delay | Trimmer VR1: scales the delay time. 1x is the circuit's (8 ms at rest) |
| Output | STEREO (OUT 1 left, OUT 2 right: the wet signal is in opposite phase on the two), OUT 1 alone, OUT 2 alone. The chosen word lights up |
| Input | Which side of a stereo input is used |
| Footswitch | The same switch as the pad, as words |
| Presets | Bar across the top: choose, step, SAVE and DELETE inside the plugin. Default can be saved over, and deleting it brings the original back |

## What is modelled

Every analogue stage runs in a nodal circuit solver (trapezoidal capacitors, Newton iteration
on the transistors, diodes and op-amps), at 88 kHz or more:

- Input: R1, C1, Q1 emitter follower (R2 510k bias), C2.
- IC1.B pre-emphasis (R4 91k with C3/R5, feedback R6 91k with C4): boosts treble about 4.4 times,
  and is the dry signal. IC1.A / IC5 mixers have the matching feedback networks, so the dry path is flat.
- Wet path: R8, the D1/D2 + C5 soft limiter, R9/R10, Q2 with the C6 bootstrap and C7: a second-order
  low-pass at about 7 kHz.
- MN3207 bucket brigade, 1024 stages = 512 clock periods, simulated clock tick by clock tick
  (so there is aliasing and clock smear when the clock is slow).
- Q3 reconstruction filter (R18 to R21, C12 to C14), C15, R22, the Q4 shunt, C16, Q5 and the mixer inputs.
- Noise gate IC7.B: gain about 4300 above 300 Hz, diode detector, C30 (attack 0.1 s, release 3.3 s).
  Any playing opens it; the wet path closes about two to three seconds after you stop.
- Two LFOs (IC4, IC6): Schmitt trigger and inverting integrator, with the unequal ramps that come from
  the 0.1 V / 3.8 V output swing. WIDTH pots and R66 / R67 sum them into the clock.
- Clock: Q10 follower, R65 / R64 and the clock generator current. Delay is 512 clock periods.
- OUT 1 = dry + 1.11 wet, OUT 2 = dry - 1.11 wet, as in the schematic.

## Assumed values

The schematic leaves these open, so they are estimates:

- The clock generator IC3 (MN3102) is modelled as a clock frequency proportional to the current set by
  Q10, with 64 kHz at rest (8 ms), limited to 12 to 110 kHz.
- Noise gate polarity (assumed: signal pulls the gate voltage negative, which opens the wet path),
  and the 2SK118 parameters (pinch-off -1 V, Idss 8 mA).
- BBD gain is taken as unity, and the transfer smear as the same as in the other chorus plugins here.
- Op-amp swings: JRC4558 about 2.8 V either side of 4.2 V.
- Wet level is trimmed so the wet path is unity at 440 Hz. The real unit is about 2 dB down.
- Power-supply sag and the true noise of the real bucket brigade are left out (noiseless).

## Tests

`TwinCamTests` (CMake option `MW_BUILD_TESTS=ON`) checks the wet response, the LFO rates and trip points,
the delay sweep, the noise gate, output modes, mix and bypass, level against bypass, every control,
all sample rates and block sizes, a mono host, and presets. Nothing was tested on Windows itself.
