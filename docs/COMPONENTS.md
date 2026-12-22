# Assemblage DAC 3.1 Platinum: component models

This file covers each named part in the Platinum: where it sits in the unit, the published figures the model uses, how the code models it, what had to be assumed, and what it does to the sound. The emulated unit is a single fixed serial number: every part value is drawn once from its production spread using fixed seeds. `tools/unit_report` prints that unit's actual values.

---

## 1. Burr-Brown PCM1704U-K (4 of them, hand-selected)

**Where:** Two per channel, one per leg of the balanced output. Leg− receives the bit-inverted word from the 74AC86.

**Published figures used** (Burr-Brown SBAS097):
- Architecture: sign-magnitude. Two complementary 23-bit current DACs share one R-2R ladder.
- Output: ±1.2 mA, with an output impedance of 1.0 kΩ.
- Errors: gain error ±1 % FSR typ, bipolar zero ±0.5 % FSR typ.
- Settling: 200 ns.
- K-grade THD+N: 0.0008 % at 0 dB and 0.006 % at −20 dB. SNR 120 dB.
- Supplies: ±5 V, with −ICC 30 mA.
- PSRR curve: about −60 to −120 dB over 10 Hz to 1 kHz.

**Model** (`PCM1704.h`):
- **Sign-magnitude conversion.** Positive codes go to ladder A and negative codes to ladder B. Each ladder has fixed bit-weight errors. The top 4 bits are laser-trimmed and keep only a residual error. The untrimmed bits scale with their weight. The lowest bits are capped at 30 % of their own weight, so the chip stays monotonic.
- **Glitches.** On every code change, the glitch charge depends on which bits switched on and which switched off. There is an extra glitch when the chip hands over from ladder A to ladder B.
- **Static errors.** Each chip gets its own gain error and bipolar zero offset.
- **Noise.** The chip's intrinsic noise is the part of its 120 dB SNR that remains after the ladder's 1 kΩ Johnson noise. The ladder noise itself is modeled in the I/V stage.
- **Supply and reference.** Ripple on the chip's ±5 V rails reaches the output through its PSRR (86 dB at 120 Hz, falling 20 dB/decade). Reference noise, low-passed by the reference decoupling, multiplies the output.
- **Calibration** (`tools/calibrate.py`). One chip, measured the way the data sheet measures it, gives −102.4 dB at 0 dBFS (target −101.9) and −83.8 dB at −20 dBFS (target −84.4).

**Hand selection** (`AssemblageDAC::selectChips`):
- The model builds a production batch of 48 K-grade chips.
- It bench-tests each chip's static linearity at 0, −20 and −60 dBFS, with the −60 dB result weighted 4x.
- It keeps the best 4 and pairs them by gain, so the two chips in each channel match most closely.
- In this unit the chosen chips score 40 to 53 LSB rms error, against a batch median of 68.

**Assumed:** The size of each bit's error, which comes from the THD+N calibration. Burr-Brown does not publish per-bit errors.

## 2. Burr-Brown OPA627BP ("throughout")

**Where, per leg:** the I/V converter, the DC servo integrator, and the Sallen-Key output amplifier, which has a BUF634 inside its loop.

**Published figures used** (SBOS165, BP grade):

| Parameter | Value |
|---|---|
| Open-loop gain | 120 dB typ |
| GBW | 16 MHz, so the dominant pole is at 16 Hz |
| Slew rate | 55 V/µs |
| Voltage noise | 15 / 8 / 5.2 / 4.5 nV/√Hz at 10 Hz / 100 Hz / 1 kHz / 10 kHz |
| Current noise | 1.6 fA/√Hz |
| PSRR | 120 dB typ |
| THD+N | 0.00003 % (1 kHz, G = +1, 3.5 V rms) |
| Output swing | ±12.3 V on ±15 V |

**Model** (`Components.h`, `OPA627`):
- **Distortion vs frequency.** The open-loop output-stage nonlinearity is divided by the actual loop gain, 1 + A(f)β, with A(f) a single-pole 120 dB / 16 MHz amplifier. Distortion therefore rises 20 dB/decade with frequency, as a real op amp's does. It is also worse in the I/V stage, where β is only 0.123 (noise gain 8.1, set by the PCM1704's 1 kΩ in parallel with the servo injection resistor), than in the unity-gain output stage.
- **Noise.** Voltage noise is a white part plus a 1/f part with a 115 Hz corner, scaled by each position's noise gain. The model reproduces the data-sheet noise curve: 15.2 / 6.6 / 4.75 / 4.52 nV/√Hz.
- **Supply rejection.** PSRR is 120 dB at DC, falling 20 dB/decade above 60 Hz, applied to the board's actual rail ripple. A 15 % mismatch between the + and − PSRR is included.
- **Limits.** Slew is limited at 55 V/µs, and the output swings softly to within 2.7 V of each rail.

**Assumed:** The open-loop H2/H3 coefficients. They are set so that a follower is at or below the data sheet's −130 dB at 1 kHz.

## 3. Burr-Brown BUF634

**Where:** Inside the output OPA627's feedback loop, driving the cable and the preamp.

**Published figures used** (SBOS030): low-IQ quiescent current 1.5 mA, 2000 V/µs, 250 mA output, gain 0.99 into 1 kΩ, 4 nV/√Hz.

**Model:** Its open-loop nonlinearity adds to the OPA627's, so it is reduced by the same loop gain. The output current into the load (49.9 Ω build-out plus 10 kΩ per pin) is drawn from the rails as class-AB current, which feeds the power-supply model.

## 4. Caddock MK132 resistors

**Where, per leg:** I/V Rf (5.23 kΩ), servo injection (2.74 kΩ) and integrator (1 MΩ), passive RC (1.00 kΩ), Sallen-Key (2 × 1.21 kΩ), and build-out (49.9 Ω).

**Published figures used** (Caddock MK data sheet, from the Parts Connection's own copy): ±1 %, TCR ≤ 50 ppm/°C, 0.75 W at +125 °C with a 175 °C maximum (about 67 °C/W), Micronox film on ceramic, non-inductive.

**Model** (`CaddockMK132`):
- **Value.** Each resistor gets its own value within tolerance (1 % at 3σ). Its TCR is drawn from N(0, 15 ppm) and clipped to ±50 ppm.
- **Self-heating.** Dissipated power heats the body through 67 °C/W with a 4 s time constant. The TCR turns that temperature into a resistance change. This modulates the I/V gain very slowly with program level, which is the classic thermal-memory effect.
- **Voltage coefficient.** Resistance depends on |V| across the part, which produces odd-order distortion.
- **Noise.** Johnson noise is computed at the 38 °C chassis temperature. Excess (current) noise is 1/f and proportional to the voltage across the resistor, so it is signal-modulated, as in real film resistors.
- **Filter corners.** They are computed from each leg's actual R and C values, not from nominal values.

**Assumed:** Caddock does not publish a voltage coefficient or a noise index for the MK series. The model uses 0.5 ppm/V and −32 dB (µV/V/decade), the low end of the film-on-ceramic class.

## 5. Black Gate electrolytics

**Where:**
- At the output of each LT1086 and LT1033 regulator (100 µF / 25 V).
- On the PCM1704 reference pins.

**Published / measured figures used:**
- The Black Gate line was made by Rubycon for Jelmax and discontinued in 2006. It uses a graphite-loaded separator, and its ESR was "low compared with conventional types". No full data sheet survives.
- Cyril Bateman, *Capacitor Sounds 6* (Electronics World, March 2003), measured a 100 µF 25 V Black Gate FK: 2nd harmonic −99 dB at 0.1 V AC with 6 V bias, and −88.8 dB at 0.2 V with 18 V bias.

**Model** (`Electrolytic` with `blackGate100u25`):
- The impedance is C plus a series resistance, a constant-tan δ loss term, ESL, and a dielectric-absorption R-C branch.
- That impedance sets how the rail network filters ripple and how stiff the rail is under the output stage's current.
- Bateman's harmonic figure is stored with the part, but its effect depends on the AC voltage across the cap. On a regulated rail that voltage is in the microvolts, so the cap's distortion contribution falls below −200 dB and is negligible.

**Assumed:** tan δ = 0.10, Rs = 60 mΩ, ESL = 18 nH, DA = 4 %.

## 6. Sanyo OS-CON (16SA100M)

**Where:** Local decoupling at the op-amp supply pins.

**Published figures used** (Sanyo SA series data sheet): 100 µF / 16 V, ESR ≤ 30 mΩ at 100 to 300 kHz, 2.74 A ripple current. Bateman found the OS-CON had the lowest ESR of his test parts but the highest distortion of his 10 V parts. That figure is stored, and as with the Black Gates it is negligible at rail-level AC.

**Model:** Same impedance model as the Black Gate, with ESR 22 mΩ and ESL 6 nH. Together with the PCB trace (15 mΩ, 40 nH) and the Black Gate, it sets the rail impedance seen by the op amps: 25 mΩ at 100 Hz.

## 7. International Rectifier HEXFRED rectifiers

**Where:** The bridges feeding the ±15 V analog supplies.

**Published figures used** (HFA04TB60):
- Forward voltage: 1.5 V typ at 4 A.
- Reverse recovery: trr 17 ns at 1 A. Qrr 40 nC and Irrm 2.9 A at 4 A, 200 A/µs.
- Soft recovery: dI(rec)/dt 280 A/µs.
- Junction capacitance: 4 pF.

**Model** (`RectifierSim` in `PowerSupply.h`):
- A full time-domain simulation at 20 ns steps, using backward Euler.
- Source: US 120 V / 60 Hz mains with typical flat-topping (−3 % 3rd harmonic, +1.2 % 5th).
- Transformer: 18 V secondary, 0.55 Ω winding resistance, 30 µH leakage, 470 pF self-capacitance.
- Diodes: piecewise-linear forward drop and charge-control stored charge (τ = 12 ns). The pair conducts in reverse until its stored charge is gone, then its current decays through a soft-recovery tail (14 ns) instead of snapping off. That tail is what limits ringing in the transformer's leakage and winding capacitance.
- Reservoir: 6,800 µF with ESR and a constant load current (55 mA on the + rail, 105 mA on the − rail).

**Result:** 23.6 V DC with 149 mV p-p of 120 Hz sawtooth ripple on the −15 V reservoir, plus the commutation transients. One mains period is kept and passed through the regulator and the capacitor network.

## 8. Regulators: LT1086 / LT1033 (±15 V) and 7805 / 7905 (PCM1704 ±5 V)

**Published figures used** (LT1086 data sheet): ripple rejection 75 dB typ at 120 Hz with the adjust pin bypassed, load regulation 0.1 %, output noise 0.003 % of Vout (10 Hz to 10 kHz, unbypassed).

**Model:**
- **Ripple.** Rejection is 75 dB, flat to 900 Hz, then degrades 20 dB/decade down to a 28 dB floor, where the output capacitors take over. The output impedance is 10 mΩ, rising inductively above 2 kHz.
- **Noise.** The noise is reduced by the bypass (by the factor Vout/Vref).
- **±5 V rails.** The 7805/7905 add another 70 dB of ripple rejection and 40 µV of noise.
- **Result.** The ripple at the op-amp pins is 7.3 µV rms. After the op amps' PSRR and the balanced output's common-mode cancellation, hum at the XLR outputs is below −150 dBFS, under the noise floor. That is what a well-regulated triple-toroid supply should give.

## 9. Dual-PLL input board (CS8414 + VCXO)

**Published figures used:**
- CS8412/14 data sheet: MCK jitter 200 ps rms. Jitter attenuation starts at about 25 kHz, with a second pole at 80 kHz. The FILT network is 1 kΩ + 47 nF.
- Assemblage spec for the 3.1: 2 ps.

**Model** (`ClockPLL.h`):
- **Input jitter.** S/PDIF jitter is data-correlated. Biphase-mark inter-symbol interference depends on each frame's actual audio words (bit count and transitions), with a scale of 120 ps. A further 80 ps of random interface jitter is added.
- **CS8414.** The CS8414's two-pole jitter transfer passes the whole audio band, and its own 200 ps VCO jitter is added.
- **Second PLL.** A type-II VCXO loop with ζ = 0.9 follows. The VCXO's phase noise is modeled in the Leeson shape: −92 dBc/Hz at 10 Hz (1/f³), −122 dBc/Hz at 100 Hz (1/f²), and a −152 dBc/Hz floor at 11.2896 MHz.
- **Loop bandwidth.** The natural frequency is set to 2.3 Hz so the recovered clock measures 2.0 ps rms above 10 Hz (`tools/jitter_bench`). That is 0.6 ps above 100 Hz.

**Assumed:** The loop bandwidth of Peter Schut's PLL and the VCXO's phase-noise numbers, which are typical of the class. Both were fitted to the published 2 ps.

---

## What the unit measures with all parts modeled (`tools/measure.py`)

| | |
|---|---|
| Frequency response | −0.02 dB at 20 Hz, −0.02 dB at 1 kHz, −0.06 dB at 15 kHz, −0.09 dB at 20 kHz |
| THD+N, 1 kHz, 0 dBFS | −102.5 dB L / −101.8 dB R (0.0008 %) |
| THD+N, −20 dBFS | −77.5 dB L / −79.2 dB R |
| Noise, digital silence | −112 dB unweighted (OPA627 I/V noise × noise gain 8.1, plus ladder and Rf Johnson noise: 27 nV/√Hz white per leg at the I/V output) |
| Hum | below −150 dBFS |
| Linearity | within 0.1 dB to −80 dBFS, 0.6 dB at −90, 1.2 dB at −110 |
| Channel gains | L −0.02 dB, R +0.05 dB (this unit's chips, resistors and caps) |
| Jitter | 2.0 ps rms above 10 Hz |
| Latency | 183 samples |
| CPU | about 5x real time, stereo 44.1 kHz, one core |

## Sources

- Burr-Brown PCM1704 data sheet SBAS097
- TI/Burr-Brown OPA627 data sheet SBOS165
- TI/Burr-Brown BUF634 data sheet SBOS030
- Caddock Type MK data sheet (Parts Connexion copy: partsconnexion.com/product_images/downloads/caddock_MK.pdf)
- Vishay/IR HFA04TB60 data sheet (vishay.com/docs/96187)
- Sanyo OS-CON SA series data sheet
- Linear Technology LT1086 data sheet
- Crystal CS8411/CS8412 data sheet (CS8414 shares the PLL)
- C. Bateman, "Capacitor Sounds 6", Electronics World, March 2003
- Black Gate (capacitor), Wikipedia
- Jeff Chan, jeffchan.com/audio/digital.html and /d2d.html (Platinum boards: K-grade PCM1704, OPA627BP, Caddock)
- Audio Electronics, June 2000, Assemblage DAC-2.6 and DAC-3.0 (gammaelectronics.xyz)
- Secrets of Home Theater & HiFi, July 2001, Assemblage 3.1 Platinum review
