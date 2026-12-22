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
//      176.4/192 kHz). Linear phase, +/-0.0001 dB passband to 0.4535 fs,
//      >120 dB stopband, 83-sample group delay at 44.1 kHz (PMD-100/200 data
//      sheet figures). The HDCD "transient filter" flag switches to a gentler
//      second filter, as the decoder does when the encoder signals it.
//   4. 1 dB of design attenuation so intersample overs from the filter do
//      not clip.
//   5. Dither mode 0 (factory default): minimum-level high-frequency-weighted
//      TPDF dither, then requantisation to the 24-bit words the PCM1704s take.
//
// Input that is not bit-exact 16-bit (24-bit or processed material) cannot
// carry HDCD codes, so it skips the decoder and gets the plain 6 dB scaling,
// exactly as the chip treats a stream with no valid HDCD packets.

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "Filters.h"
#include "Random.h"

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
            // Main filter: 168 taps per phase -> 83.9-sample group delay.
            normalLength_ = 168 * L_ - 1;
            const double cutoff = 0.5 * (0.4535 + 0.5) / (double)L_;
            auto h = designKaiserLowpass(normalLength_, cutoff, kaiserBeta(120.0));

            // HDCD transient filter: gentler, shorter, less ringing. It is
            // centred inside a zero-padded prototype of the same length so
            // both filters share one group delay and can be crossfaded.
            const int tfLen = 48 * L_ - 1;
            const double tfCut = 0.5 * (0.41 + 0.5465) / (double)L_;
            auto t = designKaiserLowpass(tfLen, tfCut, kaiserBeta(100.0));
            std::vector<double> padded((size_t)normalLength_, 0.0);
            const int offset = (normalLength_ - tfLen) / 2;
            for (int i = 0; i < tfLen; ++i) padded[(size_t)(offset + i)] = t[(size_t)i];
            filter_[0].setup(h, padded, L_);
            filter_[1].setup(h, padded, L_);
        } else {
            normalLength_ = 1;
            std::vector<double> unit {1.0};
            for (int c = 0; c < 2; ++c) filter_[c].setup(unit, unit, 1);
        }

        tfStep_ = 1.0 / (0.010 * fs * L_); // 10 ms crossfade
        intBuf_.assign((size_t)(2 * kMaxChunk), 0);
        decoded_[0].assign((size_t)kMaxChunk, 0.0);
        decoded_[1].assign((size_t)kMaxChunk, 0.0);
        scratchA_.assign((size_t)L_, 0.0);
        scratchB_.assign((size_t)L_, 0.0);
        reset();
    }

    void reset() {
        _hdcd_reset_stereo(&hdcd_, (unsigned)std::lround(fs_), 16, 2000, 0);
        for (int c = 0; c < 2; ++c) {
            filter_[c].reset();
            ditherPrev_[c] = 0.0;
        }
        ditherRng_.reseed(0x0D17E5D17E2000ull);
        tfMix_ = 0.0;
        hdcdActive_ = false;
    }

    int factor() const { return L_; }
    int groupDelayHighRate() const { return (normalLength_ - 1) / 2; }
    bool hdcdActive() const { return hdcdActive_; }

    // Processes up to kMaxChunk stereo input samples. Writes n * L 24-bit
    // codes per channel into codeL / codeR.
    void process(const double* inL, const double* inR, int n, int32_t* codeL, int32_t* codeR) {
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
            _hdcd_process_stereo(&hdcd_, intBuf_.data(), n);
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
            }
        }

        const bool tfWanted = hdcdActive_ && (hdcd_.channel[0].control & 32);
        const double tfTarget = tfWanted ? 1.0 : 0.0;

        // ---- 3/4/5: oversampling filter, headroom, dither, 24-bit words ----
        int32_t* codes[2] = {codeL, codeR};
        for (int i = 0; i < n; ++i) {
            const bool needTf = tfMix_ > 0.0 || tfTarget > 0.0;
            for (int c = 0; c < 2; ++c) {
                filter_[c].process(decoded_[c][(size_t)i], scratchA_.data(),
                                   needTf ? scratchB_.data() : nullptr);

                double mix = tfMix_;
                for (int p = 0; p < L_; ++p) {
                    if (mix < tfTarget) mix = std::min(tfTarget, mix + tfStep_);
                    else if (mix > tfTarget) mix = std::max(tfTarget, mix - tfStep_);
                    double y = scratchA_[(size_t)p];
                    if (needTf) y = y * (1.0 - mix) + scratchB_[(size_t)p] * mix;
                    y *= kHeadroom;
                    codes[c][i * L_ + p] = quantise24(y, c);
                }
                if (c == 1) tfMix_ = mix;
            }
        }
    }

private:
    int32_t quantise24(double y, int c) {
        // Mode 0 dither: first-difference (high-pass weighted) TPDF, +/-1 LSB.
        const double u = ditherRng_.uniformCentered();
        const double d = u - ditherPrev_[c];
        ditherPrev_[c] = u;
        double q = std::floor(y * 8388608.0 + d + 0.5);
        if (q > 8388607.0) q = 8388607.0;
        if (q < -8388608.0) q = -8388608.0;
        return (int32_t)q;
    }

    double fs_ = 44100.0;
    int L_ = 8;
    int normalLength_ = 1;
    PolyphaseInterpolator filter_[2]; // bank A: main filter, bank B: HDCD transient filter
    hdcd_state_stereo hdcd_ {};
    bool hdcdActive_ = false;
    double tfMix_ = 0.0;
    double tfStep_ = 0.0;
    Rng ditherRng_;
    double ditherPrev_[2] {0.0, 0.0};
    std::vector<int> intBuf_;
    std::vector<double> decoded_[2];
    std::vector<double> scratchA_, scratchB_;
};

} // namespace assemblage
