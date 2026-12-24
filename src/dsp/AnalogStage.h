// Assemblage DAC 3.1 Platinum emulation
// AnalogStage.h - one leg of a Platinum output board, built from parts.
//
// Each channel has two complete legs (one per PCM1704U-K), mirror-imaged.
// One leg, in signal order:
//
//   PCM1704U-K current output (+/-1.2 mA, 1 kOhm output resistance)
//     | zero-order hold of the 8x-rate current steps
//     | PCM1704 supply rejection (its +/-5 V from a 7805/7905) and
//     | reference noise (REF/BPO pins decoupled by Black Gate electrolytics)
//   I/V: OPA627BP, Rf = Caddock MK132 5.23 kOhm || Cf = 180 pF polystyrene
//     | -> first pole of the analog filter (~169 kHz)
//     | noise gain 1 + Rf / (1 kOhm || Rinj): op-amp voltage noise, Rf and
//     | ladder Johnson noise, Caddock excess noise, OPA627 current noise
//     | OPA627 distortion divided by its loop gain at this noise gain
//     | Caddock TCR self-heating and voltage coefficient on Rf
//   DC servo: OPA627BP integrator, 1 MOhm / 1 uF, injected through 2.74 kOhm
//     | -> 0.3 Hz high-pass on the leg
//   Passive RC: Caddock 1.00 kOhm, 1.0 nF polypropylene (~159 kHz)
//   Output: OPA627BP + BUF634 inside its loop, unity-gain Sallen-Key,
//     | Caddock 1.21 kOhm x 2, 1.2 nF / 820 pF polypropylene (~133 kHz, Q 0.6)
//     | OPA627 + BUF634 open-loop non-linearity / loop gain, slew, rail swing
//   Build-out: Caddock 49.9 Ohm into the preamp (10 kOhm per pin)
//
// Every op amp also sees its board's +/-15 V rails through its PSRR, and
// the leg reports the supply current it draws so the power-supply model can
// turn it into rail sag.

#pragma once

#include <cmath>

#include "Components.h"
#include "Filters.h"
#include "Random.h"

namespace assemblage {

struct AnalogLegValues {
    double rf = 5230.0, cf = 180e-12;          // I/V
    double rDac = 1000.0;                      // PCM1704 output resistance
    double rInj = 2740.0, rInt = 1.0e6, cInt = 1.0e-6; // servo
    double rRc = 1000.0, cRc = 1.0e-9;         // passive section
    double rSk1 = 1210.0, rSk2 = 1210.0, cSk1 = 1.2e-9, cSk2 = 820e-12; // Sallen-Key
    double rBuildOut = 49.9, rLoad = 10000.0;  // per XLR pin
    double iFullScale = 1.2e-3;                // PCM1704
    double dacPsrrDb = 86.0, dacPsrrCornerHz = 120.0; // read from the PCM1704 PSRR plot
    double refNoiseRel = 6e-9;                 // rms, reference noise after Black Gate decoupling
};

class AnalogLeg {
public:
    void prepare(double convRate, uint64_t seed, const AnalogLegValues& v = {}) {
        v_ = v;
        fs_ = convRate;
        Rng rng(seed);

        // ---- parts, each drawn from its production spread -----------------
        rf_.build(v.rf, rng);
        rInj_.build(v.rInj, rng);
        rInt_.build(v.rInt, rng);
        rRc_.build(v.rRc, rng);
        rSk1_.build(v.rSk1, rng);
        rSk2_.build(v.rSk2, rng);
        rBo_.build(v.rBuildOut, rng);
        cf_.build(v.cf, 0.01, rng);   // polystyrene 1 %
        cInt_.build(v.cInt, 0.05, rng);
        cRc_.build(v.cRc, 0.02, rng); // polypropylene 2 %
        cSk1_.build(v.cSk1, 0.02, rng);
        cSk2_.build(v.cSk2, 0.02, rng);
        rf_.prepareThermal(convRate);
        rBo_.prepareThermal(convRate);

        // ---- filter sections from the actual part values ------------------
        iv_.setup(1.0 / (2.0 * kPi * rf_.value() * cf_.value), convRate);
        servoHz_ = rf_.value() / (2.0 * kPi * rInt_.value() * cInt_.value * rInj_.value());
        servo_.setup(servoHz_, convRate);
        rc_.setup(1.0 / (2.0 * kPi * rRc_.value() * cRc_.value), convRate);
        const double rr = rSk1_.value() * rSk2_.value(), cc = cSk1_.value * cSk2_.value;
        skFc_ = 1.0 / (2.0 * kPi * std::sqrt(rr * cc));
        skQ_ = std::sqrt(rr * cc) / (cSk2_.value * (rSk1_.value() + rSk2_.value()));
        out_.setup(skFc_, skQ_, convRate);

        // ---- op amps: noise gain and feedback factor -----------------------
        const double rSrc = (v.rDac * rInj_.value()) / (v.rDac + rInj_.value());
        noiseGain_ = 1.0 + rf_.value() / rSrc;
        ivAmp_.prepare(OPA627Spec {}, 1.0 / noiseGain_, noiseGain_, convRate, seed ^ 0x1111);
        OPA627Spec outSpec;
        const BUF634 buf;
        outSpec.olH2 += buf.olH2;
        outSpec.olH3 += buf.olH3;
        outAmp_.prepare(outSpec, 1.0, 1.0, convRate, seed ^ 0x3333);

        // White noise at the I/V output (V/sqrt(Hz)): Rf Johnson, the PCM1704
        // ladder's and Rinj's Johnson current through Rf, OPA627 current noise.
        const double kT4 = 4.0 * kBoltzmann * kChassisTempK;
        const double rfv = rf_.value();
        ivWhiteDensity_ = std::sqrt(kT4 * rfv + kT4 / v.rDac * rfv * rfv + kT4 / rInj_.value() * rfv * rfv
                                    + std::pow(OPA627Spec {}.inWhite * rfv, 2.0));
        ivNoiseRms_ = whiteRmsForDensity(ivWhiteDensity_, convRate);
        // Output section: Johnson noise of the RC and Sallen-Key resistors
        const double outWhite = std::sqrt(kT4 * (rRc_.value() + rSk1_.value() + rSk2_.value()));
        outNoiseRms_ = whiteRmsForDensity(outWhite, convRate);
        noise_.reseed(seed ^ 0x4444);
        excessRf_.prepare(convRate, seed ^ 0x5555);
        excessDensity_ = CaddockMK132::excessDensityPerVoltAt1k();

        // PCM1704 supply rejection (output change, in FS, per volt of rail)
        dacPsrr_ = std::pow(10.0, -v.dacPsrrDb / 20.0) / 5.0;
        dacPsrrDeriv_ = convRate / (2.0 * kPi * v.dacPsrrCornerHz);
        // Reference noise, low-passed by the Black Gate reference decoupling (~3 Hz)
        refA_ = std::exp(-2.0 * kPi * 3.0 / convRate);
        refScale_ = v.refNoiseRel / std::sqrt((1.0 - refA_) / (1.0 + refA_));

        loadFactor_ = v.rLoad / (v.rLoad + rBo_.value());
        reset();
    }

    void reset() {
        iv_.reset();
        servo_.reset();
        rc_.reset();
        out_.reset();
        ivAmp_.reset();
        outAmp_.reset();
        rf_.resetThermal();
        rBo_.resetThermal();
        z1_ = z2_ = 0.0;
        vIvPrev_ = 0.0;
        dacRailPrev_ = 0.0;
        ref_ = 0.0;
        supplyPos_ = supplyNeg_ = 0.0;
    }

    // While the output relays are still open at power-up the servo slews
    // quickly to its operating point; fast mode reproduces that.
    void setServoFast(bool fast) { servo_.retune(fast ? 40.0 : servoHz_, fs_); }

    // Scales every noise source of this leg (1 = the real board, 0 = silent).
    void setNoiseLevel(double level) {
        noiseLevel_ = level;
        ivAmp_.setNoiseLevel(level);
        outAmp_.setNoiseLevel(level);
    }

    // Nominal pin voltage per unit of normalised PCM1704 current.
    double nominalVoltsPerFs() const { return v_.iFullScale * v_.rf * v_.rLoad / (v_.rLoad + v_.rBuildOut); }

    // current: PCM1704 output, +/-1 = +/-1.2 mA. Rails: AC deviation of this
    // board's supplies, volts. Returns the XLR pin voltage.
    double process(double current, double pos15, double neg15, double pos5, double neg5) {
        // PCM1704 supply rejection and reference noise
        const double dacRail = 0.5 * (pos5 - neg5);
        current += (dacRail + (dacRail - dacRailPrev_) * dacPsrrDeriv_) * dacPsrr_;
        dacRailPrev_ = dacRail;
        ref_ = refA_ * ref_ + (1.0 - refA_) * noise_.fastGaussian();
        current *= 1.0 + refScale_ * noiseLevel_ * ref_;

        // Zero-order hold of the conversion-rate current steps: sinc(f/fconv),
        // as a 3-tap symmetric FIR accurate to 0.001 dB in the audio band.
        const double held = (current + 22.0 * z1_ + z2_) * (1.0 / 24.0);
        z2_ = z1_;
        z1_ = current;

        // ---- I/V: OPA627BP with Caddock Rf ----------------------------------
        const double amps = held * v_.iFullScale;
        double v = amps * rf_.resistance(vIvPrev_);         // TCR self-heating + VCR
        v += ivNoiseRms_ * noiseLevel_ * noise_.fastGaussian()            // Johnson + current noise
           + vIvPrev_ * excessDensity_ * noiseLevel_ * excessRf_.next();  // Caddock excess noise
        v = iv_.process(v);                                  // Rf || Cf pole
        v += ivAmp_.noise() + ivAmp_.supplyRipple(pos15, neg15) + ivAmp_.distortion(v);
        v = ivAmp_.limit(v, 15.0 + pos15, -15.0 + neg15);
        rf_.dissipate(v);
        vIvPrev_ = v;

        // ---- DC servo (OPA627BP integrator) ---------------------------------
        v = servo_.process(v);

        // ---- passive RC, then the OPA627BP + BUF634 Sallen-Key --------------
        v = rc_.process(v + outNoiseRms_ * noiseLevel_ * noise_.fastGaussian());
        v = out_.process(v);
        v += outAmp_.noise() + outAmp_.supplyRipple(pos15, neg15) + outAmp_.distortion(v);
        v = outAmp_.limit(v, 15.0 + pos15, -15.0 + neg15);

        // ---- Caddock build-out resistor into the preamp ----------------------
        const double rbo = rBo_.resistance(v * (1.0 - loadFactor_));
        const double iLoad = v / (rbo + v_.rLoad);
        rBo_.dissipate(iLoad * rbo);
        const double vPin = v * v_.rLoad / (rbo + v_.rLoad);

        // Signal-dependent supply current: class-AB output stage into the load,
        // and the I/V op amp sinking the DAC current.
        supplyPos_ = std::max(iLoad, 0.0) + std::max(amps, 0.0);
        supplyNeg_ = std::max(-iLoad, 0.0) + std::max(-amps, 0.0);
        return vPin;
    }

    double supplyCurrentPos() const { return supplyPos_; }
    double supplyCurrentNeg() const { return supplyNeg_; }

    // Values of this particular leg (for the design notes / diagnostics).
    double rfValue() const { return rf_.value(); }
    double ivPoleHz() const { return 1.0 / (2.0 * kPi * rf_.value() * cf_.value); }
    double rcPoleHz() const { return 1.0 / (2.0 * kPi * rRc_.value() * cRc_.value); }
    double skFc() const { return skFc_; }
    double skQ() const { return skQ_; }
    double servoHz() const { return servoHz_; }
    double noiseGain() const { return noiseGain_; }
    double ivWhiteDensity() const { return ivWhiteDensity_; }

private:
    AnalogLegValues v_ {};
    double fs_ = 352800.0, servoHz_ = 0.3, skFc_ = 0.0, skQ_ = 0.0, noiseGain_ = 1.0;
    CaddockMK132 rf_, rInj_, rInt_, rRc_, rSk1_, rSk2_, rBo_;
    FilmCapacitor cf_, cInt_, cRc_, cSk1_, cSk2_;
    OnePoleLowpass iv_;
    OnePoleHighpass servo_;
    OnePoleLowpass rc_;
    SecondOrderLowpass out_;
    OPA627 ivAmp_, outAmp_;
    Rng noise_;
    PinkNoise excessRf_;
    double ivNoiseRms_ = 0.0, outNoiseRms_ = 0.0, excessDensity_ = 0.0, ivWhiteDensity_ = 0.0;
    double dacPsrr_ = 0.0, dacPsrrDeriv_ = 0.0, dacRailPrev_ = 0.0;
    double refA_ = 0.0, refScale_ = 0.0, ref_ = 0.0;
    double loadFactor_ = 1.0;
    double noiseLevel_ = 1.0;
    double z1_ = 0.0, z2_ = 0.0, vIvPrev_ = 0.0;
    double supplyPos_ = 0.0, supplyNeg_ = 0.0;
};

} // namespace assemblage
