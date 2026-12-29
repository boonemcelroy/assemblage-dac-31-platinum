# Assemblage DAC 3.1 Platinum: design notes

This plugin emulates the Assemblage DAC 3.1 Platinum (The Parts Connection / Sonic Frontiers, about 2000 to 2001) one board and one component at a time. It has two controls: the panel's PHASE button compares the original and new PMD-200 filters, and the MUTE button turns the background noise on or off. Everything else is fixed, and the other front panel buttons sit in their power-up state. Every instance of the plugin is the same physical unit: resistor tolerances, PCM1704 ladder errors, noise and jitter all come from fixed seeds.

## What the real unit contains

| Block | Real part | Source |
|---|---|---|
| S/PDIF receiver | Crystal CS8414 behind Scientific Conversion SC982-04 transformers | Audio Electronics 6/2000 |
| Jitter reduction | Peter Schut dual-PLL board (new on the 3.1), 2 ps spec | jeffchan.com, Secrets 7/2001 |
| Digital filter | Pacific Microsonics PMD-200 (HDCD decoder plus 8x filter on a 100 MIPS Motorola DSP) | jeffchan.com |
| Differential data | 74AC86 XOR gates make true and inverted words | AE 6/2000 |
| Isolation | Burr-Brown ISO150 digital couplers | AE 6/2000 |
| DACs | 4 x Burr-Brown PCM1704U-**K**, two per channel, true differential | jeffchan.com (Platinum boards) |
| I/V | LT1357 + OPA604 servo on the stock 3.0; the Platinum uses OPA627BP throughout (modeled) | AE 6/2000, jeffchan.com |
| Filter | Passive section plus active stage, 3rd order in total | AE 6/2000, jeffchan.com |
| Output | OPA627**BP** with a BUF634 inside its feedback loop (Platinum) | jeffchan.com |
| Resistors | Caddock (Platinum) | jeffchan.com |
| Power | 3 toroids, 6 bridges, 40,000 uF, LT317/337 at +/-15 V, 78xx/79xx at 5 V | AE 6/2000, Secrets 7/2001 |
| Output | Balanced XLR (RCA derived by cross-feeding the legs) | AE 6/2000 |

Platinum was sold assembled only, at $2,698 (Secrets, July 2001).

## Signal path in the code

Every named Platinum part is modeled individually. For each one, [COMPONENTS.md](COMPONENTS.md) gives the datasheet figures used, the model, the assumptions and the measured effect.

1. **S/PDIF link, CS8414 and Peter Schut VCXO PLL** (`ClockPLL.h`). The input jitter is data-correlated (it depends on the audio words actually sent) plus random. The CS8414 PLL contributes 200 ps of its own, and the VCXO loop at 2.3 Hz cleans that up. The result is 2.0 ps rms above 10 Hz, applied to every conversion of all four DACs.
2. **PMD-200** (`PMD200.h`). HDCD decoding (libhdcd), automatic gain scaling, an 8x/4x/2x linear-phase filter, the HDCD transient filter, and 1 dB of overshoot headroom. Filter details are under PMD-200 filters. The real chip then dithers and rounds to 24 bits; the emulation does not (see Precision).
3. **74AC86 XOR / ISO150.** Leg− gets the inverted word.
4. **4 × PCM1704U-K** (`PCM1704.h`). Sign-magnitude ladders A and B, fixed bit errors calibrated to K-grade THD+N, glitches, gain and zero errors, PSRR and reference noise. The four chips are the best of a 48-chip batch, paired by gain.
5. **Output legs** (`AnalogStage.h`). Each leg models:
   - the zero-order hold;
   - the OPA627BP I/V with a Caddock Rf (5.23 kΩ) and a 180 pF polystyrene cap, at noise gain 8.1;
   - the OPA627BP servo at 0.3 Hz;
   - the Caddock / polypropylene RC at 158 kHz;
   - the OPA627BP + BUF634 Sallen-Key at 133 kHz, Q 0.6;
   - the Caddock 49.9 Ω build-out into 10 kΩ per pin.

   Every corner comes from that leg's actual part values. Each op amp has loop-gain-dependent distortion, 1/f + white noise, PSRR and slew. The Caddock parts carry TCR self-heating, voltage coefficient, and Johnson plus excess noise.
6. **Power supply** (`PowerSupply.h`). Simulated from the mains: transformer, HEXFRED bridge with reverse recovery, 6,800 µF reservoirs, LT1086/LT1033, and the Black Gate + OS-CON rail network. The output stages' signal current sags the rails through the network's impedance.
7. **Balanced output and return to the host rate.** Pin 2 minus pin 3, a >140 dB linear-phase decimator, and 183 samples of reported latency. A 0 dBFS non-HDCD signal comes out at 0 dBFS. Peak-extended HDCD can reach +6 dBFS.

## Noise control

With the noise on (the default) the output is sample for sample what it was before the control existed. Off silences every additive source: PCM1704 output and reference noise, OPA627 voltage noise, Johnson and Caddock excess noise, regulator noise, and mains ripple. Rail sag caused by the signal, all distortion and glitches, and clock jitter stay, because they are how the unit responds to music and vanish without it. The random generators keep running while silenced, and the level fades over 10 ms. `tools/noise_test.cpp` checks that what the control removes from music is the noise alone, and CI runs it.

## PMD-200 filters

Two filter sets are built in, and the panel's PHASE button switches between them with a 10 ms crossfade. The original set (the default) is the one used up to 1.2.0, sample for sample: the sharp filter at every rate, plus a transient filter that is 1.1 dB down at 20 kHz but only 16 dB down at 22.05 kHz. The new set is:

| Rate | Filter | Basis |
|---|---|---|
| 44.1 / 48 kHz | ±0.0001 dB to 20 kHz, >120 dB stopband, 83.9-sample delay | PMD-100 data sheet |
| 44.1 / 48 kHz, HDCD transient flag | Flat to 16 kHz, −1.1 dB at 20 kHz, >118 dB above 22.05 kHz | Description in the HDCD paper; the curve itself is an estimate |
| 88.2 / 96 kHz | −3 dB at 0.441 fs, −132 dB from 0.538 fs, 31-sample delay | PCM1732 data sheet, a Burr-Brown chip with Pacific Microsonics' decoder; no PMD-200 figure was found |
| 176.4 / 192 kHz | Sharp filter, 83.8-sample delay | Assumption; nothing is published |

All filters are padded to one length, so the plugin's latency stays 183 samples. In the new set the transient filter comes in with a plain switch, as the paper describes. That happens per channel, on the sample that completes the hidden-code command. `tools/pmd200_test.cpp` checks all of this and CI runs it.

Sources: [PMD-100 data sheet](https://tech.juaneda.com/download/PMD100.pdf), [HDCD paper](https://tech.juaneda.com/download/hdcd.pdf), [PCM1732 data sheet](https://tech.juaneda.com/download/PCM1732.pdf).

## Precision

This is the one deliberate departure from the hardware. The real unit accepts at most 24-bit words, and its filter chip rounds to 24 bits. The emulation never rounds the audio:

- All processing is 64-bit floating point. The output has the host's own format: 32-bit float, or 64-bit in hosts that use it.
- The 24-bit code still switches the PCM1704 ladder, so the chips' bit errors and glitches are unchanged. The part of the signal below the 24th bit is carried alongside and added back.
- Only exact 16-bit input goes through the HDCD decoder, whose output is 32-bit. Other material bypasses it.
- `tools/precision_test.cpp` checks that a tone at the last bit of 32-bit audio passes at the right level. CI runs it on every build.

The modelled analog noise (-112 dB) and chip distortion are still there, because they are part of the unit's sound. The noise can be turned off (see Noise control). The output is therefore not sample-identical to the input.

## Measured performance of the emulation (`tools/measure.py`)

| Measurement | Result |
|---|---|
| Frequency response | −0.02 dB at 20 Hz, −0.02 dB at 1 kHz, −0.06 dB at 15 kHz, −0.09 dB at 20 kHz, −11 dB at 21 kHz, −98 dB at 22 kHz |
| THD+N, 1 kHz, 0 dBFS | −102.5 dB (0.0008 %) |
| THD+N, −20 dBFS | −77.5 dB L / −79.2 dB R |
| Noise, digital silence | −112 dB unweighted, 20 Hz to 20 kHz; hum below −150 dBFS |
| Linearity | within 0.1 dB to −80 dBFS, 0.6 dB at −90, 1.2 dB at −110 |
| Channel gains | L −0.02 dB, R +0.05 dB |
| Jitter | 2.0 ps rms above 10 Hz |
| Latency | 183 samples at every supported rate |
| HDCD | detected and decoded on the libhdcd test discs |
| CPU | about 5x real time for stereo 44.1 kHz on one core |

The non-HDCD path runs 7 dB below the PCM1704s' full scale: 6 dB of HDCD gain scaling plus 1 dB of overshoot headroom. That costs some of the chips' error budget, and the differential pair wins about 3 dB of it back. The real unit makes the same trade.

## Estimates (no schematic is public)

* **Filter part values.** 5.23 kΩ / 180 pF, 1 kΩ / 1 nF, and 1.21 kΩ ×2 with 1.2 nF / 820 pF were chosen to fit the documented 3rd-order topology and the 20 Hz to 20 kHz spec.
* **HDCD transient filter.** Its coefficients were never published.
* **88.2 / 96 kHz filter.** Taken from a related chip, not from the PMD-200.
* **Unpublished part parameters.** Caddock voltage coefficient and noise index, Black Gate tan δ, the VCXO phase noise, and the PLL2 bandwidth (fitted to the 2 ps spec). See COMPONENTS.md.
* **De-emphasis.** None: a host stream carries no emphasis flag.

## Licences

The plugin is under the AGPLv3 ([LICENSE](../LICENSE)). JUCE 9 is used under its AGPLv3 option and the AAX SDK under its GPLv3 option, so distributed builds must come with this source. [THIRD-PARTY-NOTICES.txt](../THIRD-PARTY-NOTICES.txt) has the notices that must ship with binaries, including libhdcd's.
