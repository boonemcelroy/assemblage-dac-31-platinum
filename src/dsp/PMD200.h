// Assemblage DAC 3.1 Platinum emulation
// PMD200.h - Pacific Microsonics PMD-200 HDCD decoder / digital filter, as
// configured on the Assemblage DAC 3.1 input board.
//
// What the chip does in the unit, in signal order:
//   1. HDCD decoding (hidden-code detection in the 16-bit LSB, peak extend,
//      low-level range extension, target-gain envelope). Implemented with the
//      BSD-licensed libhdcd decoder (third_party/libhdcd), which reproduces
//      the Pacific Microsonics decode process bit-for-bit on 16-bit input.
//   2. Gain scaling, in the factory "automatic" jumper setting: HDCD decode
//      is always one bit (6 dB) below full scale, leaving room for
//      peak-extended material, and non-HDCD material is attenuated by the
//      same 6 dB so both play at matched loudness.
//   3. 8x oversampling reconstruction filter (4x at 88.2/96 kHz, 2x at
//      176.4/192 kHz), linear phase. Two filter sets are built in and can be
//      switched while audio plays (setNewFilters). The original set is the
//      one used up to version 1.2.0, kept exactly as it was: one sharp filter
//      at every rate, and an estimated transient filter that is faded in over
//      10 ms. The new set:
//      44.1/48 kHz: +/-0.0001 dB passband to 0.4535 fs, >120 dB stopband,
//      83-sample group delay (PMD-100 data sheet).
//      88.2/96 kHz: a gentler filter with far less ringing. No PMD-200 figure
//      has been found, so this follows the one published for the PCM1732, a
//      Burr-Brown chip with Pacific Microsonics' decoder: -3 dB at 0.441 fs,
//      -132 dB from 0.538 fs, 31-sample delay.
//      176.4/192 kHz: nothing is published; the sharp filter is kept.
//      The hidden code can select an HDCD "transient filter" per channel. Its
//      coefficients were never published. The designers' paper says the
//      filters are flat below 16 kHz, differ only from 16 to 22 kHz, reject
//      strongly above Nyquist, share one group delay and are changed with a
//      plain switch, and the filter here meets that description. (Johnson and
//      Pflaumer, "Compatible Resolution Enhancement in Digital Audio Systems")
//   4. 1 dB of design attenuation so intersample overs from the filter do
//      not clip.
//   5. Output words for the PCM1704s. The real chip dithers and rounds to 24
//      bits here. The emulation deliberately does not: words keep their full
//      double-precision fraction, so 24-bit, 32-bit and 64-bit sources are
//      never requantised. With nothing rounded, no dither is needed.
//
// Input that is not bit-exact 16-bit (24-bit or processed material) cannot
// carry HDCD codes, so it skips the decoder and gets the plain 6 dB scaling,
// exactly as the chip treats a stream with no valid HDCD packets.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "Filters.h"

extern "C" {
#include "hdcd_decode2.h"
}

namespace assemblage {

class PMD200 {
public:
    static constexpr int kMaxChunk = 256;
    static constexpr double kHeadroom = 0.89125093813374556; // -1 dB

    // Oversampling factor the PMD-200 uses at a given input rate.
    static int oversamplingFor(double fs) {
        if (fs <= 50000.0) return 8;
        if (fs <= 100000.0) return 4;
        if (fs <= 200000.0) return 2;
        return 1;
    }

    void prepare(double fs) {
        fs_ = fs;
        L_ = oversamplingFor(fs);

        if (L_ > 1) {
            // Sharp filter: 168 taps per phase -> 83.9-sample group delay.
            // The gentler filters are centred inside zero-padded prototypes
            // of the same length, so every filter shares one group delay.
            normalLength_ = 168 * L_ - 1;
            const auto sharp = designKaiserLowpass(normalLength_, 0.5 * (0.4535 + 0.5) / (double)L_, kaiserBeta(120.0));

            const auto oldTransient = centred(designKaiserLowpass(48 * L_ - 1, 0.5 * (0.41 + 0.5465) / (double)L_, kaiserBeta(100.0)));

            std::vector<double> main = sharp, transient = sharp;
            if (L_ == 8)
                transient = centred(designKaiserLowpass(113 * L_ - 1, 0.4652 / (double)L_, kaiserBeta(120.0)));
            else if (L_ == 4)
                main = transient = centred(designKaiserLowpass(62 * L_ + 1, 0.4512 / (double)L_, kaiserBeta(132.0)));
            for (auto& f : filter_) f.setup({sharp, oldTransient, main, transient}, L_);
        } else {
            normalLength_ = 1;
            std::vector<double> unit {1.0};
            for (auto& f : filter_) f.setup({unit, unit, unit, unit}, 1);
        }

        fadeStep_ = 1.0 / (0.010 * fs * L_); // 10 ms crossfades

        intBuf_.assign((size_t)(2 * kMaxChunk), 0);
        decoded_[0].assign((size_t)kMaxChunk, 0.0);
        decoded_[1].assign((size_t)kMaxChunk, 0.0);
        transient_[0].assign((size_t)kMaxChunk, 0);
        transient_[1].assign((size_t)kMaxChunk, 0);
        scratchA_.assign((size_t)L_, 0.0);
        scratchB_.assign((size_t)L_, 0.0);
        scratchNew_.assign((size_t)L_, 0.0);
        reset();
    }

    void reset() {
        _hdcd_reset_stereo(&hdcd_, (unsigned)std::lround(fs_), 16, 2000, 0);
        for (int c = 0; c < 2; ++c) {
            filter_[c].reset();
        }
        hdcdActive_ = false;
        oldTransientMix_ = 0.0;
        newMix_ = newFilters_ ? 1.0 : 0.0;
    }

    // Chooses the filter set. While audio runs the change is a 10 ms
    // crossfade; both sets have the same delay and gain, so it is click-free.
    void setNewFilters(bool on) { newFilters_ = on; }
    bool newFilters() const { return newFilters_; }

    int factor() const { return L_; }
    int groupDelayHighRate() const { return (normalLength_ - 1) / 2; }
    bool hdcdActive() const { return hdcdActive_; }

    // Processes up to kMaxChunk stereo input samples. Writes n * L words
    // per channel into wordL / wordR, in 24-bit LSBs with their fraction.
    void process(const double* inL, const double* inR, int n, double* wordL, double* wordR) {
        // ---- 1/2: HDCD decode + gain scaling -------------------------------
        bool exact16 = true;
        for (int i = 0; i < n && exact16; ++i) {
            const double a = inL[i] * 32768.0, b = inR[i] * 32768.0;
            const double ra = std::nearbyint(a), rb = std::nearbyint(b);
            if (std::fabs(a - ra) > 1e-6 || std::fabs(b - rb) > 1e-6 ||
                ra < -32768.0 || ra > 32767.0 || rb < -32768.0 || rb > 32767.0)
                exact16 = false;
        }

        if (exact16) {
            for (int i = 0; i < n; ++i) {
                intBuf_[(size_t)(2 * i)] = (int)std::nearbyint(inL[i] * 32768.0);
                intBuf_[(size_t)(2 * i + 1)] = (int)std::nearbyint(inR[i] * 32768.0);
            }
            // One sample at a time, so a filter command takes effect at the
            // sample that completes it, whatever the host's buffer size. It is
            // valid only while the hidden code is present in both channels.
            for (int i = 0; i < n; ++i) {
                _hdcd_process_stereo(&hdcd_, &intBuf_[(size_t)(2 * i)], 1);
                const bool present = hdcd_.channel[0].sustain > 0 && hdcd_.channel[1].sustain > 0;
                for (int c = 0; c < 2; ++c)
                    transient_[c][(size_t)i] = present && (hdcd_.channel[c].control & 32) ? 1 : 0;
            }
            // libhdcd output: 16-bit full scale maps to 2^30, i.e. the decode
            // sits one bit (6 dB) under full scale - the PMD's own scaling.
            const double s = 1.0 / 2147483648.0;
            for (int i = 0; i < n; ++i) {
                decoded_[0][(size_t)i] = (double)intBuf_[(size_t)(2 * i)] * s;
                decoded_[1][(size_t)i] = (double)intBuf_[(size_t)(2 * i + 1)] * s;
            }
            hdcdActive_ = hdcd_.channel[0].sustain > 0 && hdcd_.channel[1].sustain > 0 &&
                          (hdcd_.channel[0].code_counterA + hdcd_.channel[0].code_counterB) > 0;
        } else {
            if (hdcdActive_ || hdcd_.channel[0].running_gain != 0 || hdcd_.channel[1].running_gain != 0)
                _hdcd_reset_stereo(&hdcd_, (unsigned)std::lround(fs_), 16, 2000, 0);
            hdcdActive_ = false;
            for (int i = 0; i < n; ++i) {
                decoded_[0][(size_t)i] = inL[i] * 0.5;
                decoded_[1][(size_t)i] = inR[i] * 0.5;
                transient_[0][(size_t)i] = transient_[1][(size_t)i] = 0;
            }
        }

        // The original set fades its transient filter in and out, and reads the
        // hidden code once per chunk, from the left channel.
        const double oldTransientTarget = hdcdActive_ && (hdcd_.channel[0].control & 32) ? 1.0 : 0.0;
        const double newTarget = newFilters_ ? 1.0 : 0.0;

        // ---- 3/4/5: oversampling filter, headroom, output words ----
        double* words[2] = {wordL, wordR};
        for (int i = 0; i < n; ++i) {
            const bool needOld = newMix_ < 1.0 || newTarget < 1.0;
            const bool needNew = newMix_ > 0.0 || newTarget > 0.0;
            const bool needOldTransient = oldTransientMix_ > 0.0 || oldTransientTarget > 0.0;
            double oldTransientMix = oldTransientMix_, newMix = newMix_;
            for (int c = 0; c < 2; ++c) {
                filter_[c].push(decoded_[c][(size_t)i]);
                if (needOld) {
                    filter_[c].compute(kOldMain, scratchA_.data());
                    if (needOldTransient) filter_[c].compute(kOldTransient, scratchB_.data());
                }
                if (needNew) filter_[c].compute(transient_[c][(size_t)i] ? kNewTransient : kNewMain, scratchNew_.data());

                oldTransientMix = oldTransientMix_;
                newMix = newMix_;
                for (int p = 0; p < L_; ++p) {
                    oldTransientMix = approach(oldTransientMix, oldTransientTarget);
                    newMix = approach(newMix, newTarget);
                    double y = 0.0;
                    if (needOld) {
                        y = scratchA_[(size_t)p];
                        if (needOldTransient) y = y * (1.0 - oldTransientMix) + scratchB_[(size_t)p] * oldTransientMix;
                    }
                    if (needNew) y = needOld ? y * (1.0 - newMix) + scratchNew_[(size_t)p] * newMix : scratchNew_[(size_t)p];
                    words[c][i * L_ + p] = toWord(y * kHeadroom);
                }
            }
            oldTransientMix_ = oldTransientMix;
            newMix_ = newMix;
        }
    }

private:
    // Scales to 24-bit LSBs, limited to the converters' full scale but not
    // rounded: the fraction below the last bit travels on to the PCM1704s.
    static double toWord(double y) { return std::clamp(y * 8388608.0, -8388608.0, kMaxWord); }
    static constexpr double kMaxWord = 8388608.0 - 1.0 / 1048576.0;

    // Filter banks, in the order prepare() sets them up.
    enum : size_t { kOldMain, kOldTransient, kNewMain, kNewTransient };

    double approach(double value, double target) const {
        return value < target ? std::min(target, value + fadeStep_) : std::max(target, value - fadeStep_);
    }

    // Zero-pads a shorter prototype to the common length, keeping its centre.
    std::vector<double> centred(const std::vector<double>& h) const {
        std::vector<double> padded((size_t)normalLength_, 0.0);
        std::copy(h.begin(), h.end(), padded.begin() + (normalLength_ - (int)h.size()) / 2);
        return padded;
    }

    double fs_ = 44100.0;
    int L_ = 8;
    int normalLength_ = 1;
    PolyphaseInterpolator filter_[2];
    bool newFilters_ = false;
    double newMix_ = 0.0;          // 0 = original filters, 1 = new filters
    double oldTransientMix_ = 0.0; // the original set's transient filter
    double fadeStep_ = 0.0;
    hdcd_state_stereo hdcd_ {};
    bool hdcdActive_ = false;
    std::vector<int> intBuf_;
    std::vector<double> decoded_[2];
    std::vector<uint8_t> transient_[2]; // per sample: use the new transient filter
    std::vector<double> scratchA_, scratchB_, scratchNew_;
};

} // namespace assemblage
