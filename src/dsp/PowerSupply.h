// Assemblage DAC 3.1 Platinum emulation
// PowerSupply.h - the power-supply board, simulated from the mains up.
//
// Topology (Audio Electronics 6/2000, Secrets 7/2001, jeffchan.com):
//   * Three toroidal transformers, six bridge rectifiers, 40,000 uF total
//     reservoir capacitance.
//   * Analog +/-15 V for each output board: bridge of International
//     Rectifier HEXFRED ultrafast soft-recovery diodes (HFA04TB60 class),
//     6,800 uF reservoir per rail, LT1086 (+) / LT1033 (-) adjustable
//     regulators with the adjust pin bypassed, a Black Gate 100 uF at each
//     regulator output, and Sanyo OS-CON 16SA100M decoupling at the op amps.
//   * PCM1704 +/-5 V: 7805 / 7905 on each output board, pre-regulated from
//     the +/-15 V rails.
//
// How it is simulated:
//   1. RectifierSim integrates the transformer secondary (winding
//      resistance, leakage inductance, winding capacitance), the diode
//      bridge (piecewise-linear forward drop + charge-control reverse
//      recovery with a soft tail) and the reservoir capacitor, at 10 ns
//      steps, from US 120 V / 60 Hz mains with typical flat-topping, until
//      the reservoir reaches steady state. One mains period of the
//      reservoir voltage is kept: 120 Hz sawtooth ripple plus the diode
//      commutation ringing.
//   2. That period is decomposed into 60 Hz harmonics and passed through
//      the regulator's ripple rejection and the rail network (regulator
//      output impedance, Black Gate, PCB trace, OS-CON) in the frequency
//      domain, giving the exact periodic ripple at the op-amp pins.
//   3. The rail impedance seen by the load at the op amps (OS-CON ||
//      trace + Black Gate || regulator) turns the signal-dependent supply
//      current of the output stages into rail voltage, every sample.
//   4. Regulator noise (LT1086 0.003 % of Vout, reduced by the adjust-pin
//      bypass) and 7805/7905 noise are added as white sources.
// All of this is computed once per process (it does not depend on the
// host sample rate) and played back with a phase accumulator.

#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <mutex>
#include <vector>

#include "Components.h"
#include "Random.h"

namespace assemblage {

// In-place radix-2 FFT (N power of two). sign = -1 forward, +1 inverse (unscaled).
inline void fftInPlace(std::vector<cplx>& a, int sign) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * kPi / (double)len * (double)sign;
        const cplx wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            cplx w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const cplx u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Rectifier diode, charge-control model.
struct DiodeSpec {
    const char* name;
    double vf0;        // knee voltage, V
    double rd;         // forward slope resistance, ohm
    double tau;        // stored-charge lifetime (Qrr ~ tau * IF), s
    double tailTau;    // recovery tail time constant: soft (long) vs snappy (short), s
};

// IR HEXFRED HFA04TB60: Vf 1.5 V at 4 A typ; trr 17 ns at 1 A; Qrr 40 nC at
// 4 A, 200 A/us; soft recovery (dI(rec)/dt 280 A/us typ).
inline DiodeSpec hexfredHFA04TB60() { return {"HEXFRED HFA04TB60", 0.95, 0.14, 12e-9, 14e-9}; }

struct RectifierParams {
    double mainsVrms = 120.0, mainsHz = 60.0;
    double mainsH3 = -0.030, mainsH5 = 0.012; // flat-topped utility waveform
    double secondaryVrms = 18.0;              // at nominal mains
    double windingR = 0.55;                   // ohm, secondary + reflected primary
    double leakageL = 30e-6;                  // H, toroid leakage
    double windingC = 470e-12;                // F, secondary self-capacitance
    ElectrolyticSpec reservoir = reservoir6800u35();
    double loadCurrent = 0.06;                // A, constant (regulator input)
    DiodeSpec diode = hexfredHFA04TB60();
};

class RectifierSim {
public:
    static constexpr int kBins = 8192; // samples per mains period kept

    // Returns one period of the reservoir terminal voltage (kBins points)
    // and its mean in dcOut.
    static std::vector<double> run(const RectifierParams& p, double& dcOut) {
        const double dt = 20e-9;
        const double period = 1.0 / p.mainsHz;
        // 64-bit: k * kBins below exceeds 32 bits, and long is 32-bit on Windows.
        const int64_t stepsPerPeriod = (int64_t)std::llround(period / dt);
        const double vpk = p.secondaryVrms * std::sqrt(2.0);
        const double w = 2.0 * kPi * p.mainsHz;
        const double C = p.reservoir.capacitance;
        const double esr = p.reservoir.rs + p.reservoir.tanDelta / (2.0 * kPi * 120.0 * C);
        const DiodeSpec& d = p.diode;
        const double R = 2.0 * d.rd + esr; // two diodes of the bridge in series with the cap
        const double V0 = 2.0 * d.vf0;
        const double L = p.leakageL, Cw = p.windingC, Rw = p.windingR;

        double iL = 0.0, vw = 0.0, vc = vpk - V0 - 0.5;
        // pair state: 0 off, +1 pair A (positive half), -1 pair B
        int state = 0;
        double q = 0.0;          // stored charge of the conducting pair
        double tailI = 0.0;      // recovery tail current (soft recovery)
        int tailPair = 0;

        std::vector<double> bins(kBins, 0.0);
        std::vector<int> counts(kBins, 0);
        const int settlePeriods = 6;

        for (int64_t n = 0; n < stepsPerPeriod * (settlePeriods + 1); ++n) {
            const double t = (double)(n + 1) * dt;
            const double th = w * t;
            // flat-topped mains: the 3rd harmonic in this phase lowers the crest
            const double e = vpk * (std::sin(th) + p.mainsH3 * std::sin(3.0 * th) + p.mainsH5 * std::sin(5.0 * th));
            // Backward-Euler step for (iL, vw, vc) with the bridge in its present state.
            // iL' = a - b vw'
            const double b = 1.0 / (L / dt + Rw);
            const double a = (L / dt * iL + e) * b;
            double vwN = 0.0, vcN = vc, ib = 0.0;

            auto solveOn = [&](int s) {
                // Conducting pair s (+1: A, -1: B). Signed bridge current out of
                // the winding node: ib = g (vw' - s vc' - s V0); the reservoir
                // receives s * ib.
                //   Cw (vw' - vw)/dt = iL' - ib,  iL' = a - b vw'
                //   C  (vc' - vc)/dt = s ib - I
                const double g = 1.0 / R;
                const double A11 = Cw / dt + b + g, A12 = -s * g;
                const double B1 = Cw / dt * vw + a + s * g * V0;
                const double A21 = -s * g, A22 = C / dt + g;
                const double B2 = C / dt * vc - g * V0 - p.loadCurrent;
                const double det = A11 * A22 - A12 * A21;
                vwN = (B1 * A22 - A12 * B2) / det;
                vcN = (A11 * B2 - A21 * B1) / det;
                ib = g * (vwN - s * vcN - s * V0);
            };
            auto solveOff = [&](double iSrc) {
                // Bridge off, except for the decaying reverse-recovery tail
                // current of the pair that just turned off (iSrc, signed node current).
                const double A11 = Cw / dt + b;
                vwN = (Cw / dt * vw + a - iSrc) / A11;
                vcN = vc + dt / C * ((double)tailPair * iSrc - p.loadCurrent);
                ib = iSrc;
            };

            if (state != 0) {
                solveOn(state);
                const double iPair = state * ib; // forward current of the conducting pair
                q += dt * (iPair - q / d.tau);
                if (iPair < 0.0 && q <= 0.0) {
                    // stored charge exhausted: soft recovery tail from the present reverse current
                    tailI = ib;
                    tailPair = state;
                    state = 0;
                    q = 0.0;
                }
            } else {
                tailI *= std::exp(-dt / d.tailTau);
                if (std::fabs(tailI) < 1e-9) { tailI = 0.0; tailPair = 0; }
                solveOff(tailI);
                if (vwN > vcN + V0) { state = +1; solveOn(state); }
                else if (vwN < -(vcN + V0)) { state = -1; solveOn(state); }
            }

            const double icap = (state != 0 ? state * ib : (double)tailPair * ib) - p.loadCurrent;
            iL = a - b * vwN;
            vw = vwN;
            vc = vcN;

            if (n >= stepsPerPeriod * settlePeriods) {
                const int64_t k = n - stepsPerPeriod * settlePeriods;
                const int bin = (int)((k * kBins) / stepsPerPeriod);
                bins[(size_t)bin] += vc + esr * icap;
                counts[(size_t)bin] += 1;
            }
        }
        double mean = 0.0;
        for (int i = 0; i < kBins; ++i) {
            bins[(size_t)i] /= std::max(1, counts[(size_t)i]);
            mean += bins[(size_t)i];
        }
        dcOut = mean / kBins;
        return bins;
    }
};

// Adjustable three-terminal regulator (LT1086 positive / LT1033 negative),
// adjust pin bypassed. LT1086 data sheet: ripple rejection 75 dB typ at
// 120 Hz (bypassed), load regulation 0.1 %, output noise 0.003 % of Vout
// (10 Hz - 10 kHz, unbypassed; the bypass cuts it by Vout / Vref).
struct RegulatorSpec {
    double rejectionDb = 75.0;
    double rejectionFlatHz = 900.0;   // loop gain starts to fall
    double rejectionFloorDb = 28.0;   // where the output capacitors take over
    double zoutDc = 0.010;            // ohm (0.1 % load regulation, 15 V, 1.5 A)
    double zoutZeroHz = 2000.0;       // inductive rise of the loop's output impedance
    double vout = 15.0;
    double vref = 1.25;
    double noiseFraction = 0.00003;   // 0.003 % of Vout, 10 Hz - 10 kHz
};

struct RailNetwork {
    ElectrolyticSpec regulatorCap = blackGate100u25();
    ElectrolyticSpec localCap = osCon16SA100M();
    double traceR = 0.015, traceL = 40e-9;
};

class PowerSupply {
public:
    // Per-conversion rail state for one output board.
    struct Rails {
        double pos15 = 0.0, neg15 = 0.0; // AC deviation at the op-amp pins, V
        double pos5 = 0.0, neg5 = 0.0;   // AC deviation at the PCM1704 pins, V
    };

    void prepare(double convRate, uint64_t seed) {
        convRate_ = convRate;
        static std::once_flag once;
        static Tables tables;
        std::call_once(once, [] { tables = buildTables(); });
        tables_ = &tables;
        phaseInc_ = 60.0 / convRate;
        rng_.reseed(seed);
        // Regulator noise: LT1086 0.003 % of 15 V in 10 kHz, / (Vout/Vref) with bypass.
        const RegulatorSpec reg;
        const double regRms10k = reg.noiseFraction * reg.vout / (reg.vout / reg.vref);
        regNoiseRms_ = whiteRmsForDensity(regRms10k / std::sqrt(10000.0), convRate);
        // 78xx/79xx: ~40 uV rms 10 Hz - 100 kHz at 5 V, then the board's 10 uF bypass.
        dacRegNoiseRms_ = whiteRmsForDensity(40e-6 / std::sqrt(100000.0), convRate);
        loadA_ = std::exp(-2.0 * kPi * tables.loadCornerHz / convRate);
        reset();
    }

    void reset() {
        phase_ = 0.0;
        for (auto& c : loadState_) c[0] = c[1] = 0.0;
    }

    // Scales the background the supply adds, mains ripple and regulator noise
    // (1 = the real supply, 0 = clean DC). Rail sag from the signal is part of
    // the unit's response to music and always stays.
    void setNoiseLevel(double level) { noiseLevel_ = level; }

    double railImpedance() const { return tables_->zRailLowFreq; }

    // Advances one conversion. supplyCurrent[ch][0/1]: extra current drawn
    // from the + / - 15 V rails of board ch (A, signal-dependent part).
    void next(const double supplyCurrent[2][2], Rails out[2]) {
        const double pos = phase_ * RectifierSim::kBins;
        const int i0 = (int)pos;
        const double fr = pos - i0;
        const int i1 = (i0 + 1) % RectifierSim::kBins;
        auto lerp = [&](const std::vector<double>& t) { return t[(size_t)i0] + fr * (t[(size_t)i1] - t[(size_t)i0]); };
        const double ripPos = noiseLevel_ * lerp(tables_->opampPos);
        const double ripNeg = noiseLevel_ * lerp(tables_->opampNeg);
        const double ripDac = noiseLevel_ * lerp(tables_->dacRipple);
        phase_ += phaseInc_;
        if (phase_ >= 1.0) phase_ -= 1.0;

        const double z = tables_->zRailLowFreq;
        for (int ch = 0; ch < 2; ++ch) {
            // rail sag from the signal current, through the rail impedance's own corner
            for (int r = 0; r < 2; ++r)
                loadState_[ch][r] = loadA_ * loadState_[ch][r] + (1.0 - loadA_) * supplyCurrent[ch][r] * z;
            out[ch].pos15 = ripPos - loadState_[ch][0] + regNoiseRms_ * noiseLevel_ * rng_.fastGaussian();
            out[ch].neg15 = ripNeg + loadState_[ch][1] + regNoiseRms_ * noiseLevel_ * rng_.fastGaussian();
            out[ch].pos5 = ripDac + dacRegNoiseRms_ * noiseLevel_ * rng_.fastGaussian();
            out[ch].neg5 = -ripDac + dacRegNoiseRms_ * noiseLevel_ * rng_.fastGaussian();
        }
    }

    // Diagnostics for the design notes.
    static double rawRipplePeakToPeak() { return diag().rawPP; }
    static double opampRippleRms() { return diag().opRms; }

private:
    struct Tables {
        std::vector<double> opampPos, opampNeg, dacRipple;
        double zRailLowFreq = 0.0, loadCornerHz = 1000.0;
        double rawPP = 0.0, opRms = 0.0;
    };
    static Tables& diag() {
        static Tables t;
        return t;
    }

    static std::vector<double> throughRegulatorAndNetwork(const std::vector<double>& raw, double extraRejectionDb,
                                                          double& zLow, double& loadCorner) {
        const int n = (int)raw.size();
        std::vector<cplx> X((size_t)n);
        double mean = 0.0;
        for (double v : raw) mean += v;
        mean /= n;
        for (int i = 0; i < n; ++i) X[(size_t)i] = cplx(raw[(size_t)i] - mean, 0.0);
        fftInPlace(X, -1);

        const RegulatorSpec reg;
        const RailNetwork net;
        const Electrolytic bg(net.regulatorCap), os(net.localCap);
        const double r0 = std::pow(10.0, -(reg.rejectionDb + extraRejectionDb) / 20.0);
        const double rFloor = std::pow(10.0, -reg.rejectionFloorDb / 20.0);

        auto zout = [&](double f) { return cplx(reg.zoutDc, reg.zoutDc * f / reg.zoutZeroHz); };
        auto ztrace = [&](double f) { return cplx(net.traceR, 2.0 * kPi * f * net.traceL); };

        for (int k = 1; k < n / 2; ++k) {
            const double f = 60.0 * k;
            // regulator ripple rejection: flat, then rising 20 dB/dec, limited at the floor
            cplx rej = r0 * cplx(1.0, f / reg.rejectionFlatHz);
            if (std::abs(rej) > rFloor) rej *= rFloor / std::abs(rej);
            const cplx zbg = bg.impedance(f), zos = os.impedance(f), zt = ztrace(f);
            const cplx zDown = zt + zos;
            const cplx zA = (zbg * zDown) / (zbg + zDown);
            const cplx h = rej * (zA / (zout(f) + zA)) * (zos / zDown);
            X[(size_t)k] *= h;
            X[(size_t)(n - k)] = std::conj(X[(size_t)k]);
        }
        X[0] = 0.0;
        X[(size_t)(n / 2)] = 0.0;
        fftInPlace(X, +1);
        std::vector<double> out((size_t)n);
        for (int i = 0; i < n; ++i) out[(size_t)i] = X[(size_t)i].real() / n;

        // Load impedance at the op-amp pins: OS-CON || (trace + (Black Gate || regulator))
        auto zLoad = [&](double f) {
            const cplx zup = (bg.impedance(f) * zout(f)) / (bg.impedance(f) + zout(f));
            const cplx zz = os.impedance(f);
            const cplx zr = ztrace(f) + zup;
            return (zz * zr) / (zz + zr);
        };
        zLow = std::abs(zLoad(100.0));
        // corner where the load impedance has fallen 3 dB (caps take over)
        loadCorner = 1.0e6;
        for (double f = 100.0; f < 1.0e6; f *= 1.05)
            if (std::abs(zLoad(f)) < zLow / std::sqrt(2.0)) { loadCorner = f; break; }
        return out;
    }

    static Tables buildTables() {
        Tables t;
        // + 15 V rail: 4 x OPA627 (servo, I/V x2... see AnalogStage) + BUF634 + 7805 feed
        RectifierParams pos;
        pos.loadCurrent = 0.055;
        RectifierParams neg = pos;
        neg.loadCurrent = 0.105; // PCM1704 -ICC 30 mA each through the 7905
        double dcPos = 0.0, dcNeg = 0.0;
        const auto rawPos = RectifierSim::run(pos, dcPos);
        const auto rawNeg = RectifierSim::run(neg, dcNeg);

        double zl = 0.0, lc = 0.0;
        t.opampPos = throughRegulatorAndNetwork(rawPos, 0.0, zl, lc);
        auto negMag = throughRegulatorAndNetwork(rawNeg, 0.0, zl, lc);
        // the negative rail's reservoir sags toward ground: invert sign
        t.opampNeg.resize(negMag.size());
        for (size_t i = 0; i < negMag.size(); ++i) t.opampNeg[i] = -negMag[i];
        // PCM1704 rails: the 15 V ripple once more through a 7805 (~70 dB)
        t.dacRipple.resize(t.opampPos.size());
        for (size_t i = 0; i < t.opampPos.size(); ++i) t.dacRipple[i] = t.opampPos[i] * std::pow(10.0, -70.0 / 20.0);
        t.zRailLowFreq = zl;
        t.loadCornerHz = lc;

        double mn = 1e9, mx = -1e9, ss = 0.0;
        for (double v : rawNeg) { mn = std::min(mn, v); mx = std::max(mx, v); }
        for (double v : t.opampNeg) ss += v * v;
        t.rawPP = mx - mn;
        t.opRms = std::sqrt(ss / t.opampNeg.size());
        diag() = t;
        return t;
    }

    double convRate_ = 352800.0, phase_ = 0.0, phaseInc_ = 0.0;
    double regNoiseRms_ = 0.0, dacRegNoiseRms_ = 0.0, loadA_ = 0.0;
    double noiseLevel_ = 1.0;
    double loadState_[2][2] {};
    const Tables* tables_ = nullptr;
    Rng rng_;
};

} // namespace assemblage
