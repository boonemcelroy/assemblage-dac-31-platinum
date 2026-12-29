// Assemblage DAC 3.1 Platinum emulation
// Components.h - models of the individual parts on the Platinum boards.
//
//   CaddockMK132    Caddock Micronox power-film resistor: tolerance, TCR
//                   with self-heating, voltage coefficient, Johnson noise
//                   and signal-modulated (excess / current) noise.
//   FilmCapacitor   Polypropylene / polystyrene filter capacitors.
//   Electrolytic    Black Gate and OS-CON capacitors: C, ESR(f) from tan
//                   delta, ESL, impedance vs frequency, dielectric absorption.
//   PinkNoise       1/f noise source (op-amp flicker noise, resistor excess
//                   noise) with an analytically known spectral density.
//   OPA627BP        Burr-Brown OPA627BP op amp: finite open-loop gain and
//                   GBW, loop-gain-dependent distortion, slew rate, 1/f +
//                   white voltage noise, current noise, frequency-dependent
//                   PSRR, rail swing.
//   BUF634          Burr-Brown BUF634 buffer inside the OPA627 loop.
//
// Every datasheet value used is quoted next to the constant, with the
// source in docs/COMPONENTS.md.

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "Filters.h"
#include "Random.h"

namespace assemblage {

constexpr double kBoltzmann = 1.380649e-23;
constexpr double kChassisTempK = 273.15 + 38.0; // inside a closed chassis with 3 toroids and 10 regulators

using cplx = std::complex<double>;

// ---------------------------------------------------------------------------
// PinkNoise: Voss-McCartney generator. Row k is a fresh random value held
// for 2^(k+1) samples (rows are updated in turn by the trailing zeros of a
// counter), plus one white term; the sum has a 1/f spectrum from fs/2 down
// to fs / 2^(rows+1). One random draw per sample. densitySquaredAt() gives
// the exact one-sided PSD (sum of sample-and-hold spectra), so sources can
// be scaled to datasheet nV/sqrt(Hz) figures.
// ---------------------------------------------------------------------------
class PinkNoise {
public:
    void prepare(double fs, uint64_t seed, double lowestHz = 2.0) {
        fs_ = fs;
        rng_.reseed(seed);
        rows_ = 1;
        while (fs / std::ldexp(1.0, rows_ + 1) > lowestHz && rows_ < 30) ++rows_;
        values_.assign((size_t)rows_, 0.0);
        for (auto& v : values_) v = rng_.fastGaussian();
        sum_ = 0.0;
        for (double v : values_) sum_ += v;
        counter_ = 0;
        scale_ = 1.0;
        scale_ = 1.0 / std::sqrt(densitySquaredAt(1000.0));
    }

    // One-sided PSD (units^2 / Hz) of next() at frequency f.
    double densitySquaredAt(double f) const {
        const double w = 2.0 * kPi * f / fs_;
        double psd = 2.0 / fs_; // white term
        for (int k = 0; k < rows_; ++k) {
            const double P = std::ldexp(1.0, k + 1);
            const double num = std::sin(P * w / 2.0), den = std::sin(w / 2.0);
            psd += 2.0 / fs_ * (num * num) / (P * den * den);
        }
        return psd * scale_ * scale_;
    }

    // Sample with a density of 1/sqrt(Hz) at 1 kHz, falling as 1/sqrt(f).
    double next() {
        ++counter_;
        int k = 0;
        uint64_t c = counter_;
        while (k < rows_ - 1 && (c & 1u) == 0) { c >>= 1; ++k; }
        const double nv = rng_.fastGaussian();
        sum_ += nv - values_[(size_t)k];
        values_[(size_t)k] = nv;
        return (sum_ + rng_.fastGaussian()) * scale_;
    }

private:
    double fs_ = 48000.0, scale_ = 1.0, sum_ = 0.0;
    int rows_ = 1;
    uint64_t counter_ = 0;
    std::vector<double> values_;
    Rng rng_;
};

// White noise with a given one-sided density (units / sqrt(Hz)).
inline double whiteRmsForDensity(double density, double fs) { return density * std::sqrt(0.5 * fs); }

// ---------------------------------------------------------------------------
// Caddock MK132 (Micronox film on ceramic, 0.75 W).
//   Tolerance  +/-1 % standard                      (Caddock MK data sheet)
//   TCR        <= 50 ppm/C, 5 Ohm - 5 MOhm           (Caddock MK data sheet)
//   Power      0.75 W at +125 C, max +175 C          (Caddock MK data sheet)
//   -> thermal resistance ~ (175-125)/0.75 = 67 C/W
//   Voltage coefficient and current-noise index are not published; values
//   are the low end of the film-on-ceramic class (see docs/COMPONENTS.md).
// ---------------------------------------------------------------------------
class CaddockMK132 {
public:
    static constexpr double kTolerance = 0.01;
    static constexpr double kTcrMax = 50e-6;
    static constexpr double kThetaCPerW = 67.0;
    static constexpr double kThermalTauS = 4.0;       // body + leads, radial power film
    static constexpr double kVcrPerVolt = 0.5e-6;     // assumed (|V| dependent)
    static constexpr double kNoiseIndexDb = -32.0;    // assumed, uV/V per decade

    void build(double nominal, Rng& rng) {
        nominal_ = nominal;
        // Production spread: tolerance treated as 3 sigma; TCR as N(0, 15 ppm) clipped to spec.
        value_ = nominal * (1.0 + (kTolerance / 3.0) * std::clamp(rng.gaussian(), -3.0, 3.0));
        tcr_ = std::clamp(15e-6 * rng.gaussian(), -kTcrMax, kTcrMax);
        vcr_ = kVcrPerVolt * (0.6 + 0.4 * rng.uniform());
        tempRise_ = 0.0;
    }

    void prepareThermal(double fs) { thermalA_ = std::exp(-1.0 / (kThermalTauS * fs)); }
    void resetThermal() { tempRise_ = 0.0; }

    double nominal() const { return nominal_; }
    double value() const { return value_; }

    // Resistance with the present self-heating and the voltage across it.
    double resistance(double volts) const {
        return value_ * (1.0 + tcr_ * tempRise_ + vcr_ * std::fabs(volts));
    }

    // Integrates dissipated power into the body temperature rise.
    void dissipate(double volts) {
        const double p = volts * volts / value_;
        tempRise_ = thermalA_ * tempRise_ + (1.0 - thermalA_) * p * kThetaCPerW;
    }

    double tempRise() const { return tempRise_; }

    // Johnson noise density, V/sqrt(Hz).
    double johnsonDensity() const { return std::sqrt(4.0 * kBoltzmann * kChassisTempK * value_); }

    // Excess (1/f) noise: v_rms / V_applied per decade = 10^(NI/20) uV/V.
    // For S(f) = K / f the power per decade is K ln(10); returns sqrt(K) at
    // 1 kHz relative to 1 V applied, i.e. the density at 1 kHz per volt.
    static double excessDensityPerVoltAt1k() {
        const double perDecade = 1e-6 * std::pow(10.0, kNoiseIndexDb / 20.0);
        const double k = perDecade * perDecade / std::log(10.0);
        return std::sqrt(k / 1000.0);
    }

private:
    double nominal_ = 1000.0, value_ = 1000.0, tcr_ = 0.0, vcr_ = 0.0;
    double tempRise_ = 0.0, thermalA_ = 0.0;
};

// Polypropylene / polystyrene film capacitor: tolerance only (dissipation
// factor < 0.0005 and dielectric absorption < 0.05 % are below anything
// the filter positions can show).
struct FilmCapacitor {
    double value = 1e-9;
    void build(double nominal, double tolerance, Rng& rng) {
        value = nominal * (1.0 + (tolerance / 3.0) * std::clamp(rng.gaussian(), -3.0, 3.0));
    }
};

// ---------------------------------------------------------------------------
// Aluminium electrolytic / organic-semiconductor capacitor.
//   Impedance: Z = ESR(f) + j(wL - 1/(wC)), ESR(f) = Rs + tan(delta)/(wC),
//   plus dielectric absorption branches (series R-C pairs in parallel).
//   Non-linearity: second-order voltage coefficient fitted to Cyril
//   Bateman's 100 Hz measurements (Electronics World, Mar 2003) - applied to
//   the AC voltage across the part. In this unit the electrolytics sit on
//   regulated rails, where the AC voltage is microvolts.
// ---------------------------------------------------------------------------
struct ElectrolyticSpec {
    const char* name;
    double capacitance;     // F
    double rs;              // ohm, frequency-independent series resistance
    double tanDelta;        // at 120 Hz
    double esl;             // H
    double daFraction;      // dielectric absorption, fraction of C
    double daTau;           // s
    double h2At100mV;       // 2nd harmonic of current at 0.1 V AC, 6 V bias (Bateman), linear ratio
};

// Black Gate (Rubycon for Jelmax) 100 uF / 25 V, graphite-separator
// electrolytic. Bateman, EW Mar 2003: 100 uF 25 V Black Gate FK, 0.1 V
// across, 6 V bias: 2nd harmonic -99 dB. tan delta / ESR from the Black
// Gate standard series being "low ESR compared with conventional types".
inline ElectrolyticSpec blackGate100u25() {
    return {"Black Gate 100uF/25V", 100e-6, 0.06, 0.10, 18e-9, 0.04, 0.35, std::pow(10.0, -99.0 / 20.0)};
}

// Sanyo OS-CON 16SA100M (organic semiconductor, TCNQ salt).
// Sanyo SA series data sheet: ESR max 30 mOhm at 100-300 kHz, 2.74 A ripple.
// Bateman measured OS-CON distortion as the worst of his 10 V parts
// (0.025 % at 0.5 V), so its non-linearity is larger even though ESR is lowest.
inline ElectrolyticSpec osCon16SA100M() {
    return {"OS-CON 16SA100M", 100e-6, 0.022, 0.025, 6e-9, 0.01, 0.15, std::pow(10.0, -78.0 / 20.0)};
}

// Reservoir: 105 C computer-grade aluminium electrolytic, 6,800 uF / 35 V.
inline ElectrolyticSpec reservoir6800u35() {
    return {"6800uF/35V reservoir", 6800e-6, 0.012, 0.18, 25e-9, 0.05, 1.0, 0.0};
}

class Electrolytic {
public:
    explicit Electrolytic(const ElectrolyticSpec& s = blackGate100u25()) : spec_(s) {}
    const ElectrolyticSpec& spec() const { return spec_; }

    cplx impedance(double f) const {
        const double w = 2.0 * kPi * std::max(f, 1e-3);
        const double c = spec_.capacitance;
        // dielectric loss at constant tan(delta) plus the electrolyte/foil series resistance
        const double esr = spec_.rs + spec_.tanDelta / (w * c);
        cplx zMain = cplx(esr, w * spec_.esl - 1.0 / (w * c));
        // dielectric absorption: series R-C branch in parallel with the main capacitance
        if (spec_.daFraction > 0.0) {
            const double cda = c * spec_.daFraction;
            const double rda = spec_.daTau / cda;
            const cplx zDa = cplx(rda, -1.0 / (w * cda));
            const cplx zC = cplx(0.0, -1.0 / (w * c));
            const cplx zPar = (zC * zDa) / (zC + zDa);
            zMain = cplx(esr, w * spec_.esl) + zPar;
        }
        return zMain;
    }

private:
    ElectrolyticSpec spec_;
};

// ---------------------------------------------------------------------------
// OPA627BP. Burr-Brown data sheet SBOS165 (BP grade values):
//   Open-loop gain   120 dB typ (112 min)   GBW 16 MHz    Slew 55 V/us
//   Voltage noise    15 nV @10 Hz, 8 @100 Hz, 5.2 @1 kHz, 4.5 @10 kHz
//   Current noise    1.6 fA/sqrt(Hz)
//   PSRR             120 dB typ (106 min) at DC
//   THD+N            0.00003 % at 1 kHz, G = +1, 3.5 V rms
//   Output swing     +/-12.3 V typ into 1 kOhm on +/-15 V
//   Quiescent        7 mA
// ---------------------------------------------------------------------------
struct OPA627Spec {
    double a0 = 1.0e6;              // 120 dB
    double gbw = 16.0e6;
    double slewVPerS = 55.0e6;
    double enWhite = 4.5e-9;        // V/sqrt(Hz) at 10 kHz
    double enCornerHz = 115.0;      // fits 15 nV @10 Hz, 8 @100 Hz, 5.2 @1 kHz
    double inWhite = 1.6e-15;       // A/sqrt(Hz)
    double psrrDcDb = 120.0;
    double psrrCornerHz = 60.0;     // PSRR falls 20 dB/dec above this (dominant pole)
    double swingMargin = 2.7;       // V below each rail at the currents involved
    double iq = 7.0e-3;
    // Open-loop output-stage non-linearity, as fractions at 10 V output.
    // Chosen so a unity-gain follower at 3.5 V rms reads -130 dB THD at
    // 1 kHz (the data sheet's 0.00003 %) and rises 20 dB/decade with frequency.
    double olH2 = 1.2e-3;
    double olH3 = 2.2e-3;
};

class OPA627 {
public:
    // beta: feedback factor at audio frequencies (1 for a follower,
    // Rin / (Rin + Rf) for an I/V stage).
    void prepare(const OPA627Spec& s, double beta, double noiseGain, double fs, uint64_t seed) {
        spec_ = s;
        beta_ = beta;
        noiseGain_ = noiseGain;
        fs_ = fs;
        const double fp = s.gbw / s.a0; // dominant pole, 16 Hz
        loopDc_ = 1.0 + s.a0 * beta;
        derivScale_ = fs / (2.0 * kPi * fp); // d/dt / wp in samples
        psrrDc_ = std::pow(10.0, -s.psrrDcDb / 20.0);
        psrrDeriv_ = fs / (2.0 * kPi * s.psrrCornerHz);
        slewPerSample_ = s.slewVPerS / fs;
        pink_.prepare(fs, seed ^ 0x627ull);
        white_.reseed(seed ^ 0x6270ull);
        // white part, and flicker part scaled so en^2 = enW^2 (1 + fc/f)
        whiteRms_ = whiteRmsForDensity(s.enWhite, fs);
        pinkAt1k_ = s.enWhite * std::sqrt(s.enCornerHz / 1000.0);
        reset();
    }

    void reset() {
        ePrev_ = 0.0;
        rPrev_ = 0.0;
        yPrev_ = 0.0;
    }

    // Closed-loop error added to the ideal output v (volts) of this stage:
    // the open-loop non-linearity divided by (1 + A(f) beta).
    double distortion(double v) {
        const double x = v / 10.0;
        const double eOl = 10.0 * (spec_.olH2 * x * x + spec_.olH3 * x * x * x);
        // E(f) = (1 + jf/fp) / (1 + A0 beta), valid well below GBW * beta
        const double e = (eOl + (eOl - ePrev_) * derivScale_) / loopDc_;
        ePrev_ = eOl;
        return e;
    }

    // Output-referred supply ripple: (v+ + v-) through PSRR(f), times noise gain.
    double supplyRipple(double vPos, double vNeg) {
        const double r = 0.5 * (vPos + vNeg) + 0.5 * (vPos - vNeg) * 0.15; // +/- PSRR mismatch
        const double y = (r + (r - rPrev_) * psrrDeriv_) * psrrDc_ * noiseGain_;
        rPrev_ = r;
        return y;
    }

    // Output-referred input voltage noise (white + 1/f), times noise gain.
    double noise() { return (whiteRms_ * white_.fastGaussian() + pinkAt1k_ * pink_.next()) * noiseGain_ * noiseLevel_; }

    // Scales that noise (1 = the real part, 0 = silent).
    void setNoiseLevel(double level) { noiseLevel_ = level; }

    double inputCurrentNoiseDensity() const { return spec_.inWhite; }

    // Slew-rate limit and rail swing of the output.
    double limit(double v, double vPosRail, double vNegRail) {
        const double d = std::clamp(v - yPrev_, -slewPerSample_, slewPerSample_);
        double y = yPrev_ + d;
        const double hi = vPosRail - spec_.swingMargin, lo = vNegRail + spec_.swingMargin;
        if (y > hi - 0.5) y = (hi - 0.5) + 0.5 * std::tanh((y - (hi - 0.5)) / 0.5);
        if (y < lo + 0.5) y = (lo + 0.5) + 0.5 * std::tanh((y - (lo + 0.5)) / 0.5);
        yPrev_ = y;
        return y;
    }

    double quiescent() const { return spec_.iq; }

private:
    OPA627Spec spec_ {};
    double beta_ = 1.0, noiseGain_ = 1.0, fs_ = 352800.0;
    double loopDc_ = 1.0, derivScale_ = 0.0, ePrev_ = 0.0;
    double psrrDc_ = 1e-6, psrrDeriv_ = 0.0, rPrev_ = 0.0;
    double slewPerSample_ = 1.0, yPrev_ = 0.0;
    double whiteRms_ = 0.0, pinkAt1k_ = 0.0;
    double noiseLevel_ = 1.0;
    PinkNoise pink_;
    Rng white_;
};

// ---------------------------------------------------------------------------
// BUF634 (low-quiescent mode, inside the OPA627 loop). Data sheet SBOS030:
//   Iq 1.5 mA (low-IQ) / 15 mA (wide-BW); 2000 V/us; 250 mA continuous;
//   gain 0.99 at 1 kOhm load; noise 4 nV/sqrt(Hz).
// Its own gain error and non-linearity are inside the op-amp loop, so they
// appear divided by the loop gain; they are folded into the OPA627's
// open-loop terms (olH2/olH3) through extraOl().
// ---------------------------------------------------------------------------
struct BUF634 {
    double iq = 1.5e-3;
    // Open-loop output non-linearity added to the op amp's (fraction at 10 V),
    // dominated by the class-AB output pair driving the cable and preamp.
    double olH3 = 0.8e-3;
    double olH2 = 0.3e-3;
};

} // namespace assemblage
