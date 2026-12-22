// Assemblage DAC 3.1 Platinum emulation
// ClockPLL.h - the 3.1's input board clock chain: S/PDIF interface jitter,
// the CS8414 receiver PLL, and Peter Schut's second, VCXO-based PLL.
//
//   S/PDIF input jitter
//     * data-correlated: the cable's limited bandwidth makes each biphase-
//       mark transition land early or late depending on the preceding bit
//       pattern (inter-symbol interference). Its value per frame is derived
//       from the actual audio words being received, so this jitter is
//       correlated with the music, as in a real link.
//     * random interface jitter (transport, cable, reflections).
//   CS8414 PLL (first PLL)
//     * jitter transfer: low-pass, attenuation starting at ~25 kHz with a
//       second pole at 80 kHz (CS8411/12 data sheet, Fig. 3, FILT network
//       1 kOhm + 47 nF). At frame rate this passes the whole audio band.
//     * its own VCO jitter: 200 ps rms on MCK (CS8412 data sheet).
//   VCXO PLL (second PLL)
//     * type-II PI loop locking a VCXO to the CS8414 clock; narrow natural
//       frequency, so everything above it - the 200 ps of the CS8414 and the
//       interface jitter - is low-passed away.
//     * VCXO phase noise (Leeson shape: 1/f^3, 1/f^2, white floor) for an
//       11.2896 MHz crystal oscillator, high-passed by the loop.
//   The loop bandwidth is chosen so the recovered clock lands on the 3.1's
//   2 ps specification; measure with tools/jitter_bench.
//
// Output: the timing error (seconds) of each conversion of the PCM1704s.

#pragma once

#include <cmath>
#include <cstdint>

#include "Components.h"
#include "Random.h"

namespace assemblage {

struct ClockPLLParams {
    // S/PDIF link
    double dataJitterRms = 120e-12;   // s, ISI on a typical 75-ohm coax link
    double randomJitterRms = 80e-12;  // s
    // CS8414
    double pll1Pole1Hz = 25000.0, pll1Pole2Hz = 80000.0;
    double cs8414VcoJitterRms = 200e-12; // MCK jitter, data sheet
    // VCXO PLL
    double pll2NaturalHz = 2.3;   // tuned: 2 ps rms above 10 Hz (tools/jitter_bench)
    double pll2Damping = 0.9;
    // VCXO phase noise, dBc/Hz at offsets (11.2896 MHz fundamental crystal VCXO)
    double vcxoF0 = 11.2896e6;
    double vcxoL10 = -92.0;    // at 10 Hz, 1/f^3 region
    double vcxoL100 = -122.0;  // at 100 Hz, 1/f^2 region
    double vcxoFloor = -152.0; // white phase floor
};

class ClockPLL {
public:
    void prepare(double fs, int oversampling, uint64_t seed, const ClockPLLParams& p = {}) {
        p_ = p;
        fs_ = fs;
        L_ = oversampling;
        rng_.reseed(seed);

        // CS8414 jitter transfer: two real poles, bilinear at frame rate
        pll1a_.setup(p.pll1Pole1Hz, fs);
        pll1b_.setup(p.pll1Pole2Hz, fs);

        // VCXO PLL: phi_out[n+1] = phi_out[n] + kp e + integ, integ += ki e
        const double wn = 2.0 * kPi * p.pll2NaturalHz;
        kp_ = 2.0 * p.pll2Damping * wn / fs;
        ki_ = (wn / fs) * (wn / fs);

        // VCXO free-running noise, in seconds of timing error.
        //   1/f^2 region (white FM): random walk with
        //     S_tau(f) = 2 * 10^(L/10) / (2 pi f0)^2,  sigma = sqrt(S_tau(f) (2 pi f)^2 / (2 fs))
        //   1/f^3 region (flicker FM): integrated pink noise
        const double w0 = 2.0 * kPi * p.vcxoF0;
        const double sTau100 = 2.0 * std::pow(10.0, p.vcxoL100 / 10.0) / (w0 * w0);
        wfmSigma_ = std::sqrt(sTau100 * std::pow(2.0 * kPi * 100.0, 2.0) / (2.0 * fs));
        // flicker FM: at 10 Hz the 1/f^3 term dominates; S_tau(10) from L(10)
        const double sTau10 = 2.0 * std::pow(10.0, p.vcxoL10 / 10.0) / (w0 * w0);
        const double sTau10Wfm = sTau100 * 100.0; // the 1/f^2 part extrapolated to 10 Hz
        const double sTau10Ffm = std::max(0.0, sTau10 - sTau10Wfm);
        // integrating pink noise of density d(1k)/sqrt(f/1k) gives S_tau = d^2 1000 fs^2 / ((2 pi f)^2 f) ... at 10 Hz:
        flicker_.prepare(fs, seed ^ 0xF11CE2ull, 0.5);
        ffmScale_ = std::sqrt(sTau10Ffm * std::pow(2.0 * kPi * 10.0, 2.0) * 10.0 / (1000.0 * fs * fs));
        // white phase floor, spread over the conversion-rate Nyquist band
        const double sTauFloor = 2.0 * std::pow(10.0, p.vcxoFloor / 10.0) / (w0 * w0);
        floorRms_ = whiteRmsForDensity(std::sqrt(sTauFloor), fs * oversampling);

        dataScale_ = p.dataJitterRms;
        reset();
    }

    void reset() {
        phiOut_ = 0.0;
        integ_ = 0.0;
        vcxoDrift_ = 0.0;
        current_ = 0.0;
        pll1a_.reset();
        pll1b_.reset();
    }

    // Called once per input frame with the 24-bit words of both subframes
    // as they travel on the S/PDIF link.
    void frame(int32_t wordL, int32_t wordR) {
        // Biphase-mark ISI: a '1' adds a mid-cell transition; long runs of
        // equal bits shift the following edges. The per-frame timing offset
        // is modelled as the normalised imbalance of transitions (ones count)
        // plus the run-length structure (bit changes), for both subframes.
        const double in = dataScale_ * (isiMetric(wordL) + isiMetric(wordR)) * 0.5
                        + p_.randomJitterRms * rng_.fastGaussian();
        // CS8414: input jitter through its transfer, plus its own VCO jitter
        const double j1 = pll1b_.process(pll1a_.process(in)) + p_.cs8414VcoJitterRms * rng_.fastGaussian();

        // VCXO PLL
        const double e = j1 - phiOut_;
        integ_ += ki_ * e;
        vcxoDrift_ += wfmSigma_ * rng_.fastGaussian() + ffmScale_ * flicker_.next();
        phiOut_ += kp_ * e + integ_ + vcxoDrift_ - lastDrift_;
        lastDrift_ = vcxoDrift_;
        current_ = phiOut_;
    }

    // Timing error of one conversion (called L times per frame).
    double conversion() { return current_ + floorRms_ * rng_.fastGaussian(); }

private:
    static int popcount32(uint32_t x) {
        x = x - ((x >> 1) & 0x55555555u);
        x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
        return (int)((((x + (x >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24);
    }

    static double isiMetric(int32_t w) {
        const uint32_t u = (uint32_t)w & 0xFFFFFFu;
        const int ones = popcount32(u);
        const int changes = popcount32((u ^ (u >> 1)) & 0x7FFFFFu);
        // random data: ones ~ 12 +/- 2.45, changes ~ 11.5 +/- 2.4
        return 0.7 * (ones - 12.0) / 2.449 + 0.7 * (changes - 11.5) / 2.398;
    }

    ClockPLLParams p_ {};
    double fs_ = 44100.0;
    int L_ = 8;
    Rng rng_;
    OnePoleLowpass pll1a_, pll1b_;
    double kp_ = 0.0, ki_ = 0.0;
    double phiOut_ = 0.0, integ_ = 0.0, vcxoDrift_ = 0.0, lastDrift_ = 0.0, current_ = 0.0;
    double wfmSigma_ = 0.0, ffmScale_ = 0.0, floorRms_ = 0.0, dataScale_ = 0.0;
    PinkNoise flicker_;
};

} // namespace assemblage
