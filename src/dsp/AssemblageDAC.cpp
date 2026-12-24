// Assemblage DAC 3.1 Platinum emulation
// AssemblageDAC.cpp - wiring of the complete unit. See AssemblageDAC.h.

#include "AssemblageDAC.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace assemblage {

namespace {
// Serial-number seed: every instance is the same physical unit.
constexpr uint64_t kUnitSeed = 0x0A55E3B1A6E31ull;

uint64_t seedFor(uint64_t a, uint64_t b) {
    return kUnitSeed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
}

// Static linearity of a chip, as a parts-selection bench would measure it:
// rms ladder error (in LSBs) over full-scale, -20 dBFS and -60 dBFS sines,
// the low-level one weighted up (the "linearity grade").
double linearityScore(const PCM1704& chip) {
    double s = 0.0;
    const int n = 4096;
    const double levels[3] = {0.999, 0.1, 0.001};
    const double weights[3] = {1.0, 1.0, 4.0};
    for (int lvl = 0; lvl < 3; ++lvl) {
        const double a = levels[lvl] * 8388607.0;
        double acc = 0.0;
        for (int i = 0; i < n; ++i) {
            const int32_t code = (int32_t)std::lround(a * std::sin(2.0 * kPi * (i + 0.37) / n));
            const double e = chip.staticErrorLsb(code);
            acc += e * e;
        }
        s += weights[lvl] * acc / n;
    }
    return std::sqrt(s / 6.0);
}
} // namespace

AssemblageDAC::AssemblageDAC() { prepare(44100.0); }

// "Hand-selected" PCM1704U-K: Parts Connection graded the Platinum's DACs.
// Here a production batch of 48 K-grade chips is built, each is measured
// for static linearity, the best four are kept, and they are paired so the
// two chips sharing a channel have the closest gains.
void AssemblageDAC::selectChips() {
    constexpr int kBatch = 48;
    const PCM1704Calibration cal {};
    struct Candidate { int index; uint64_t seed; double score, gain; };
    std::vector<Candidate> batch;
    for (int i = 0; i < kBatch; ++i) {
        PCM1704 c;
        const uint64_t seed = seedFor(1000 + (uint64_t)i, 77);
        c.build(seed, cal, 352800.0);
        batch.push_back({i, seed, linearityScore(c), c.gain()});
    }
    std::vector<double> scores;
    for (auto& c : batch) scores.push_back(c.score);
    std::nth_element(scores.begin(), scores.begin() + kBatch / 2, scores.end());
    batchMedian_ = scores[kBatch / 2];

    std::sort(batch.begin(), batch.end(), [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
    std::array<Candidate, 4> best {batch[0], batch[1], batch[2], batch[3]};
    // pair by gain: sort the four by gain, adjacent pairs are closest
    std::sort(best.begin(), best.end(), [](const Candidate& a, const Candidate& b) { return a.gain < b.gain; });
    for (int ch = 0; ch < 2; ++ch)
        for (int l = 0; l < 2; ++l) {
            const auto& c = best[(size_t)(ch * 2 + l)];
            chipSeed_[ch][l] = c.seed;
            chipIndex_[ch][l] = c.index;
            chipScore_[ch][l] = c.score;
        }
    chipsSelected_ = true;
}

// The random sources keep running while silenced, so turning the noise back on
// continues them, and with the noise on the output is unaffected by the control.
void AssemblageDAC::applyNoiseLevel(double level) {
    noiseLevel_ = level;
    for (int ch = 0; ch < 2; ++ch)
        for (int l = 0; l < 2; ++l) {
            dac_[ch][l].setNoiseLevel(level);
            leg_[ch][l].setNoiseLevel(level);
        }
    psu_.setNoiseLevel(level);
}

void AssemblageDAC::prepare(double sampleRate) {
    fs_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    pmd_.prepare(fs_);
    L_ = pmd_.factor();
    convRate_ = fs_ * (double)L_;
    noiseStep_ = 1.0 / (0.010 * fs_);

    if (!chipsSelected_) selectChips();

    // ---- Output boards ------------------------------------------------------
    const PCM1704Calibration chipCal {};
    for (int ch = 0; ch < 2; ++ch)
        for (int l = 0; l < 2; ++l) {
            dac_[ch][l].build(chipSeed_[ch][l], chipCal, convRate_);
            leg_[ch][l].prepare(convRate_, seedFor(11 + (uint64_t)ch, 21 + (uint64_t)l));
        }

    // ---- Input board clock and the power supply ------------------------------
    clock_.prepare(fs_, L_, seedFor(31, 7));
    psu_.prepare(convRate_, seedFor(41, 3));

    // ---- Return to the host rate -------------------------------------------
    if (L_ > 1) {
        const int d1 = pmd_.groupDelayHighRate();
        const double transition = (0.5 - 0.4535) / (double)L_; // normalised to conv rate
        const double atten = 140.0;
        const int wanted = (int)std::ceil((atten - 7.95) / (14.36 * transition));
        const int wantedHalf = wanted / 2;
        const int m = (d1 + wantedHalf + L_ - 1) / L_;
        const int half = m * L_ - d1;
        const int n2 = 2 * half + 1;
        const double cutoff = 0.5 * (0.4535 + 0.5) / (double)L_;
        const auto h = designKaiserLowpass(n2, cutoff, kaiserBeta(atten));
        decimator_[0].setup(h);
        decimator_[1].setup(h);
        latency_ = m;
    } else {
        decimator_[0].setup({1.0});
        decimator_[1].setup({1.0});
        latency_ = 0;
    }

    // 0 dBFS non-HDCD in -> 0 dBFS out: balanced = 2 x pin voltage at 0.5 x
    // full-scale current (HDCD gain scaling) x the PMD's 1 dB headroom.
    outScale_ = 1.0 / (leg_[0][0].nominalVoltsPerFs() * PMD200::kHeadroom);

    const int maxHigh = PMD200::kMaxChunk * L_;
    for (int c = 0; c < 2; ++c) {
        words_[c].assign((size_t)maxHigh, 0.0);
        inBuf_[c].assign((size_t)PMD200::kMaxChunk, 0.0);
        outBuf_[c].assign((size_t)PMD200::kMaxChunk, 0.0);
    }
    reset();
}

void AssemblageDAC::reset() {
    pmd_.reset();
    for (int ch = 0; ch < 2; ++ch) {
        for (int l = 0; l < 2; ++l) {
            dac_[ch][l].reset();
            leg_[ch][l].reset();
            prevCurrent_[ch][l] = 0.0;
            supplyCurrent_[ch][l] = 0.0;
        }
        decimator_[ch].reset();
    }
    clock_.reset();
    psu_.reset();
    applyNoiseLevel(noiseOn_ ? 1.0 : 0.0);

    // Let the DC servos and filters settle on silence (the real unit mutes
    // its outputs with relays while it locks), so there is no start-up thump.
    for (auto& ch : leg_)
        for (auto& l : ch) l.setServoFast(true);
    const int settle = (int)(fs_ * 0.15);
    for (int done = 0; done < settle;) {
        const int n = std::min(PMD200::kMaxChunk, settle - done);
        std::fill(inBuf_[0].begin(), inBuf_[0].begin() + n, 0.0);
        std::fill(inBuf_[1].begin(), inBuf_[1].begin() + n, 0.0);
        processChunk(inBuf_[0].data(), inBuf_[1].data(), outBuf_[0].data(), outBuf_[1].data(), n);
        done += n;
    }
    for (auto& ch : leg_)
        for (auto& l : ch) l.setServoFast(false);
}

void AssemblageDAC::process(float* const* channels, int numChannels, int numSamples) {
    processBlock(channels, numChannels, numSamples);
}

void AssemblageDAC::process(double* const* channels, int numChannels, int numSamples) {
    processBlock(channels, numChannels, numSamples);
}

template <typename Sample>
void AssemblageDAC::processBlock(Sample* const* channels, int numChannels, int numSamples) {
    if (numChannels <= 0 || numSamples <= 0) return;
    Sample* left = channels[0];
    Sample* right = numChannels > 1 ? channels[1] : nullptr;

    for (int start = 0; start < numSamples;) {
        const int n = std::min(PMD200::kMaxChunk, numSamples - start);
        for (int i = 0; i < n; ++i) {
            inBuf_[0][(size_t)i] = (double)left[start + i];
            inBuf_[1][(size_t)i] = right ? (double)right[start + i] : (double)left[start + i];
        }
        processChunk(inBuf_[0].data(), inBuf_[1].data(), outBuf_[0].data(), outBuf_[1].data(), n);
        for (int i = 0; i < n; ++i) {
            left[start + i] = (Sample)outBuf_[0][(size_t)i];
            if (right) right[start + i] = (Sample)outBuf_[1][(size_t)i];
        }
        start += n;
    }
}

void AssemblageDAC::processChunk(const double* inL, const double* inR, double* outL, double* outR, int n) {
    // Digital input board: HDCD decode, 8x filter.
    pmd_.process(inL, inR, n, words_[0].data(), words_[1].data());

    double* outs[2] = {outL, outR};
    PowerSupply::Rails rails[2];
    auto word = [](double x) {
        return (int32_t)std::clamp(std::lround(x * 8388608.0), -8388608L, 8388607L);
    };
    const double noiseTarget = noiseOn_ ? 1.0 : 0.0;
    for (int i = 0; i < n; ++i) {
        if (noiseLevel_ != noiseTarget)
            applyNoiseLevel(noiseOn_ ? std::min(1.0, noiseLevel_ + noiseStep_) : std::max(0.0, noiseLevel_ - noiseStep_));

        // The words on the S/PDIF link set this frame's data-correlated jitter.
        clock_.frame(word(inL[i]), word(inR[i]));

        for (int p = 0; p < L_; ++p) {
            const int idx = i * L_ + p;
            const double tau = clock_.conversion(); // one master clock for all four chips
            psu_.next(supplyCurrent_, rails);       // one power supply, two output boards

            for (int ch = 0; ch < 2; ++ch) {
                // The 24-bit code switches the ladder; what lies below its last
                // bit is carried alongside, so nothing is rounded away.
                const double w = words_[ch][(size_t)idx];
                const double whole = std::floor(w);
                const int32_t code = (int32_t)whole;
                const double fraction = w - whole - 0.5; // from the centre of the code
                // 74AC86 XOR: leg- receives the bit-inverted word
                const int32_t codes[2] = {code, ~code};
                const double fractions[2] = {fraction, -fraction};
                double v[2];
                double iPos = 0.0, iNeg = 0.0;
                for (int l = 0; l < 2; ++l) {
                    double c = dac_[ch][l].convert(codes[l], fractions[l]);
                    // Sampling-instant error: the current step lands tau early/late
                    const double slope = (c - prevCurrent_[ch][l]) * convRate_;
                    prevCurrent_[ch][l] = c;
                    c += slope * tau;
                    v[l] = leg_[ch][l].process(c, rails[ch].pos15, rails[ch].neg15, rails[ch].pos5, rails[ch].neg5);
                    iPos += leg_[ch][l].supplyCurrentPos();
                    iNeg += leg_[ch][l].supplyCurrentNeg();
                }
                supplyCurrent_[ch][0] = iPos;
                supplyCurrent_[ch][1] = iNeg;
                // Balanced output: pin 2 minus pin 3
                decimator_[ch].push(v[0] - v[1]);
                if (p == 0) outs[ch][i] = decimator_[ch].compute() * outScale_;
            }
        }
    }
}

} // namespace assemblage
