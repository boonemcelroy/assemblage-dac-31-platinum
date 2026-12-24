// Assemblage DAC 3.1 Platinum emulation
// PCM1704.h - Burr-Brown PCM1704U-K 24-bit sign-magnitude R-2R DAC.
//
// Datasheet facts the model is built on (Burr-Brown SBAS097):
//   * Input: 24-bit binary two's complement.
//   * Architecture: BiCMOS sign-magnitude. Two complementary 23-bit current
//     DACs ("A" for positive codes, "B" for negative codes) share one R-2R
//     ladder, so the bits that switch around zero are the LSBs, not the MSB.
//     This is why the chip has no major-carry error at the zero crossing.
//   * Output: +/-1.2 mA current, 1 kOhm output impedance.
//   * Gain error +/-1 % FSR typ, bipolar zero error +/-0.5 % FSR typ.
//   * Settling 200 ns to +/-0.0003 % FSR.
//   * K grade THD+N: 0.0008 % at 0 dBFS, 0.006 % at -20 dBFS (typ).
//   * SNR 120 dB typ (A-weighted).
//
// What the model does per conversion:
//   1. Splits the code into sign and 23-bit magnitude, exactly as the chip
//      does (positive codes -> ladder A, negative codes -> ladder B using
//      the one's-complement magnitude).
//   2. Adds the fixed weight errors of every ladder bit that is switched on.
//      The errors are drawn once from a seeded generator (laser-trimmed
//      upper bits, untrimmed lower bits scaled by bit weight) and
//      calibrated with tools/calibrate.py so a single chip measures
//      -102 dB THD+N at 0 dBFS and -84 dB at -20 dBFS: the K-grade figures.
//   3. Adds switching glitch charge, which depends on which bits turned on
//      and off since the previous code (asymmetric on/off switching).
//   4. Applies the chip's gain error, bipolar zero offset, and output noise.
//
// The bit-error sums use byte-wise lookup tables, so a conversion costs a
// handful of table reads instead of 23 multiply-adds.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "Random.h"

namespace assemblage {

struct PCM1704Calibration {
    // Bit-weight errors, in 24-bit LSBs (1 sigma). The top kTrimmedBits of
    // each ladder are laser-trimmed at the factory and keep only a small
    // residual; the untrimmed bits below follow
    //   sigma_k = midErrorLsb * (w_k / w_top_untrimmed)^errorExponent.
    double msbErrorLsb = 28.0;   // trimmed-bit residual
    double midErrorLsb = 66.0;   // largest untrimmed bit
    double errorExponent = 0.18;
    // Glitch charge of an MSB switching event, in LSB-samples at the 8x rate.
    double msbGlitchLsb = 60.0;
    // On/off switching asymmetry (0 = symmetric, no net glitch).
    double glitchAsymmetry = 0.05;
    // Extra glitch when the chip hands over between ladder A and ladder B.
    double signGlitchLsb = 2.0;
    // Gain error (1 sigma, fraction of full scale).
    double gainErrorSigma = 0.004;
    // Bipolar zero error (1 sigma, fraction of full scale).
    double zeroErrorSigma = 0.002;
    // Intrinsic output noise (current sources and reference), dB relative to
    // a full-scale sine, 20 kHz bandwidth. The ladder's own 1 kOhm Johnson
    // noise is modelled explicitly in the I/V stage, so this is only the
    // remainder of the data sheet's 120 dB SNR.
    double noiseDbFs20k = -126.0;
};

class PCM1704 {
public:
    static constexpr int kBits = 24;
    static constexpr int kMagBits = 23;
    static constexpr double kFullScale = 8388608.0; // 2^23
    static constexpr int kTrimmedBits = 4;
    // A low-order ladder bit cannot be off by more than a fraction of its own
    // weight (keeps the chip monotonic at the bottom, as measured PCM1704s are).
    static constexpr double kLowBitRelativeCap = 0.3;

    void build(uint64_t seed, const PCM1704Calibration& cal, double convRate) {
        Rng rng(seed);
        cal_ = cal;

        for (int ladder = 0; ladder < 2; ++ladder) {
            std::array<double, kMagBits> bitErr {};
            std::array<double, kMagBits> glitchOn {};
            std::array<double, kMagBits> glitchOff {};
            for (int k = 0; k < kMagBits; ++k) {
                const double weight = std::ldexp(1.0, k);         // in LSBs
                const int topUntrimmed = kMagBits - 1 - kTrimmedBits;
                const double sigma = (k > topUntrimmed)
                    ? cal.msbErrorLsb
                    : std::min(cal.midErrorLsb * std::pow(weight / std::ldexp(1.0, topUntrimmed), cal.errorExponent),
                               kLowBitRelativeCap * weight);
                bitErr[(size_t)k] = sigma * rng.gaussian();
                const double g = cal.msbGlitchLsb * (weight / std::ldexp(1.0, kMagBits - 1));
                // each bit's switch has its own slight asymmetry around the nominal
                const double asym = cal.glitchAsymmetry * (1.0 + 0.5 * rng.gaussian());
                glitchOn[(size_t)k] = g * (1.0 + asym);
                glitchOff[(size_t)k] = g * (1.0 - asym);
            }
            buildTables(bitErr, errTable_[ladder]);
            buildTables(glitchOn, onTable_[ladder]);
            buildTables(glitchOff, offTable_[ladder]);
        }

        gain_ = 1.0 + cal.gainErrorSigma * rng.gaussian();
        zero_ = cal.zeroErrorSigma * rng.gaussian();

        // White noise: the requested level is for a 20 kHz band; spread it
        // over the full converter Nyquist band.
        const double fullScaleSineRms = 1.0 / std::sqrt(2.0);
        const double rmsIn20k = fullScaleSineRms * std::pow(10.0, cal.noiseDbFs20k / 20.0);
        noiseRms_ = rmsIn20k * std::sqrt((convRate * 0.5) / 20000.0);

        noiseRng_.reseed(seed ^ 0xA5A5A5A55A5A5A5Aull);
        prevMag_ = 0;
        prevLadder_ = 0;
    }

    void reset() {
        prevMag_ = 0;
        prevLadder_ = 0;
    }

    // code: 24-bit two's complement value in [-2^23, 2^23-1].
    // fraction: what the source holds below the 24th bit, in LSBs from the
    // centre of the code (-0.5 .. 0.5). The real chip has no such input; the
    // emulation adds it linearly so high-resolution audio is not truncated.
    // Returns output current normalised to +/-1 = +/-1.2 mA.
    double convert(int32_t code, double fraction = 0.0) {
        const int ladder = (code < 0) ? 1 : 0;
        const uint32_t mag = (uint32_t)((code < 0) ? (-(int64_t)code - 1) : code) & 0x7FFFFFu;

        // Static value: magnitude + 1/2 LSB centring (sign-magnitude codes
        // sit symmetrically around zero), plus ladder bit errors.
        double value = (double)mag + 0.5 + lookup(errTable_[ladder], mag);
        if (ladder) value = -value;
        value += fraction;

        // Dynamic glitch charge from bits switching since the last code.
        double glitch = 0.0;
        if (ladder == prevLadder_) {
            const uint32_t toggled = mag ^ prevMag_;
            const uint32_t turnedOn = toggled & mag;
            const uint32_t turnedOff = toggled & prevMag_;
            glitch = lookup(onTable_[ladder], turnedOn) - lookup(offTable_[ladder], turnedOff);
            if (ladder) glitch = -glitch;
        } else {
            // Hand-over between ladders: the old ladder switches fully off,
            // the new one switches on.
            const double off = lookup(offTable_[prevLadder_], prevMag_);
            const double on = lookup(onTable_[ladder], mag);
            glitch = (ladder ? -on : on) - (prevLadder_ ? -off : off)
                   + (ladder ? -cal_.signGlitchLsb : cal_.signGlitchLsb);
        }
        prevMag_ = mag;
        prevLadder_ = ladder;

        const double out = gain_ * (value + glitch) / kFullScale + zero_;
        return out + noiseRms_ * noiseLevel_ * noiseRng_.fastGaussian();
    }

    // Scales the chip's output noise (1 = the real chip, 0 = silent).
    void setNoiseLevel(double level) { noiseLevel_ = level; }

    double gain() const { return gain_; }

    // Static transfer error of a code, in LSBs (ladder bit errors only):
    // what a linearity test of this chip on a bench would show.
    double staticErrorLsb(int32_t code) const {
        const int ladder = (code < 0) ? 1 : 0;
        const uint32_t mag = (uint32_t)((code < 0) ? (-(int64_t)code - 1) : code) & 0x7FFFFFu;
        const double e = lookup(errTable_[ladder], mag);
        return ladder ? -e : e;
    }

private:
    using Tables = std::array<std::array<double, 256>, 3>;

    static void buildTables(const std::array<double, kMagBits>& perBit, Tables& t) {
        for (int byte = 0; byte < 3; ++byte)
            for (int v = 0; v < 256; ++v) {
                double s = 0.0;
                for (int b = 0; b < 8; ++b) {
                    const int bit = byte * 8 + b;
                    if (bit < kMagBits && (v >> b) & 1) s += perBit[(size_t)bit];
                }
                t[(size_t)byte][(size_t)v] = s;
            }
    }

    static double lookup(const Tables& t, uint32_t bits) {
        return t[0][bits & 0xFF] + t[1][(bits >> 8) & 0xFF] + t[2][(bits >> 16) & 0x7F];
    }

    PCM1704Calibration cal_ {};
    Tables errTable_[2] {};
    Tables onTable_[2] {};
    Tables offTable_[2] {};
    double gain_ = 1.0;
    double zero_ = 0.0;
    double noiseRms_ = 0.0;
    double noiseLevel_ = 1.0;
    Rng noiseRng_;
    uint32_t prevMag_ = 0;
    int prevLadder_ = 0;
};

} // namespace assemblage
