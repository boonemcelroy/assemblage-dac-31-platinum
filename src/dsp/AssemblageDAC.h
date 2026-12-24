// Assemblage DAC 3.1 Platinum emulation
// AssemblageDAC.h - the complete unit.
//
// Signal path (one block per physical board/component of the real unit):
//
//   Digital input board
//     S/PDIF link + CS8414 receiver + Peter Schut VCXO PLL ...... ClockPLL
//     PMD-200 HDCD decoder / 8x filter .......................... PMD200
//     74AC86 XOR: true and inverted data for the differential pair
//     ISO150 galvanic isolators (bit-transparent)
//   Left and right output boards (mirror images)
//     2 x PCM1704U-K per channel, hand-selected and matched ...... PCM1704
//     OPA627BP I/V + Caddock Rf, OPA627BP servo, Caddock/PP RC,
//     OPA627BP + BUF634 Sallen-Key, Caddock build-out ........... AnalogLeg
//     Balanced XLR output (pin 2 minus pin 3)
//   Power supply board
//     Mains, 3 toroids, HEXFRED bridges, 6,800 uF reservoirs,
//     LT1086/LT1033, Black Gate + OS-CON rail network, 7805/7905 PowerSupply
//
// The converter section runs at the PMD-200 output rate (8 x fs at 44.1 and
// 48 kHz). The balanced output is brought back to the host rate with a
// >140 dB linear-phase decimator whose passband is flat to 0.4535 fs, so the
// host sees what a perfect analog-to-digital capture of the XLR outputs
// would contain.
//
// Level: a 0 dBFS non-HDCD sine produces about 2 V rms per pin (4 V rms
// balanced) inside the model and comes back out at 0 dBFS. Peak-extended
// HDCD material decodes up to +6 dBFS, as it does at the unit's outputs.

#pragma once

#include <cstdint>
#include <vector>

#include "AnalogStage.h"
#include "ClockPLL.h"
#include "PCM1704.h"
#include "PMD200.h"
#include "PowerSupply.h"
#include "Random.h"

namespace assemblage {

class AssemblageDAC {
public:
    AssemblageDAC();

    // Call before processing and whenever the sample rate changes.
    void prepare(double sampleRate);
    void reset();

    // Processes one or two channels in place. Mono input drives both
    // channels of the unit and returns the left output.
    void process(float* const* channels, int numChannels, int numSamples);
    void process(double* const* channels, int numChannels, int numSamples);

    // Total latency the host should compensate, in host samples.
    int latencySamples() const { return latency_; }

    // Switches the PMD-200 between the filters used up to 1.2.0 (off, the
    // default) and the new ones. Safe while audio runs; call it from the same
    // thread as process().
    void setNewFilters(bool on) { pmd_.setNewFilters(on); }

    // Background noise of the unit: hiss of the converters, op amps, resistors
    // and regulators, and mains hum. On (the default) is the real unit. Off
    // leaves everything else as it is: filters, converter and op-amp
    // distortion, rail sag and clock jitter. Changes fade over 10 ms. Call it
    // from the same thread as process().
    void setNoise(bool on) { noiseOn_ = on; }
    bool noise() const { return noiseOn_; }

    bool hdcdActive() const { return pmd_.hdcdActive(); }
    int oversampling() const { return L_; }

    // Diagnostics (design notes, tests)
    const AnalogLeg& leg(int ch, int l) const { return leg_[ch][l]; }
    int selectedChip(int ch, int l) const { return chipIndex_[ch][l]; }
    double chipScore(int ch, int l) const { return chipScore_[ch][l]; }
    double batchMedianScore() const { return batchMedian_; }

private:
    void selectChips();
    void applyNoiseLevel(double level);
    template <typename Sample>
    void processBlock(Sample* const* channels, int numChannels, int numSamples);
    void processChunk(const double* inL, const double* inR, double* outL, double* outR, int n);

    double fs_ = 44100.0;
    double convRate_ = 352800.0;
    int L_ = 8;
    int latency_ = 0;
    double outScale_ = 1.0;
    bool noiseOn_ = true;
    double noiseLevel_ = 1.0, noiseStep_ = 1.0;

    PMD200 pmd_;
    PCM1704 dac_[2][2]; // [channel][leg]
    AnalogLeg leg_[2][2];
    ClockPLL clock_;
    PowerSupply psu_;
    DecimatingFir decimator_[2];
    double prevCurrent_[2][2] {};
    double supplyCurrent_[2][2] {};

    // PCM1704 hand selection
    uint64_t chipSeed_[2][2] {};
    int chipIndex_[2][2] {};
    double chipScore_[2][2] {};
    double batchMedian_ = 0.0;
    bool chipsSelected_ = false;

    std::vector<double> words_[2]; // 24-bit LSBs, fraction kept
    std::vector<double> inBuf_[2], outBuf_[2];
};

} // namespace assemblage
