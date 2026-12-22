// Assemblage DAC 3.1 Platinum emulation
// Filters.h - FIR design, polyphase interpolation/decimation, and the
// analog filter sections (bilinear-transformed with frequency prewarping).
//
// All signal processing is done in double precision: the emulated unit's
// error terms live 110-140 dB below full scale, which is right at the edge
// of what 32-bit float can represent.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace assemblage {

constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------------------
// FIR design helpers
// ---------------------------------------------------------------------------

// Zeroth-order modified Bessel function of the first kind (series).
inline double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x * 0.25;
    for (int k = 1; k < 200; ++k) {
        term *= q / ((double)k * (double)k);
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

// Kaiser beta for a given stopband attenuation in dB.
inline double kaiserBeta(double attenuationDb) {
    if (attenuationDb > 50.0) return 0.1102 * (attenuationDb - 8.7);
    if (attenuationDb >= 21.0)
        return 0.5842 * std::pow(attenuationDb - 21.0, 0.4) + 0.07886 * (attenuationDb - 21.0);
    return 0.0;
}

// Dot product with four independent accumulators: lets the compiler keep
// several multiply-adds in flight (and use SIMD) without -ffast-math.
inline double dot(const double* a, const double* b, int n) {
    double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
    int k = 0;
    for (; k + 4 <= n; k += 4) {
        s0 += a[k] * b[k];
        s1 += a[k + 1] * b[k + 1];
        s2 += a[k + 2] * b[k + 2];
        s3 += a[k + 3] * b[k + 3];
    }
    for (; k < n; ++k) s0 += a[k] * b[k];
    return (s0 + s1) + (s2 + s3);
}

// Linear-phase lowpass, Kaiser-windowed sinc. Odd length, unity DC gain.
// cutoff is normalised to the sample rate (0 .. 0.5).
inline std::vector<double> designKaiserLowpass(int length, double cutoff, double beta) {
    if (length % 2 == 0) ++length;
    std::vector<double> h((size_t)length);
    const int mid = length / 2;
    const double i0b = besselI0(beta);
    double sum = 0.0;
    for (int n = 0; n < length; ++n) {
        const int m = n - mid;
        const double x = 2.0 * cutoff * (double)m;
        const double sinc = (m == 0) ? 1.0 : std::sin(kPi * x) / (kPi * x);
        const double r = (double)m / (double)mid;
        const double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0b;
        h[(size_t)n] = 2.0 * cutoff * sinc * w;
        sum += h[(size_t)n];
    }
    for (auto& v : h) v /= sum;
    return h;
}

// ---------------------------------------------------------------------------
// Polyphase interpolator: one input sample in, L output samples out.
// The prototype filters run at the high rate and have unity DC gain; the
// interpolator applies the factor L internally. Two coefficient banks share
// one input history, so a second filter can be switched in without a
// discontinuity and costs nothing while it is not being computed.
// ---------------------------------------------------------------------------
class PolyphaseInterpolator {
public:
    void setup(const std::vector<double>& protoA, const std::vector<double>& protoB, int factor) {
        L_ = factor;
        const int n = (int)std::max(protoA.size(), protoB.size());
        taps_ = (n + L_ - 1) / L_;
        split(protoA, phasesA_);
        split(protoB, phasesB_);
        history_.assign((size_t)(2 * taps_), 0.0);
        pos_ = 0;
    }

    void reset() {
        std::fill(history_.begin(), history_.end(), 0.0);
        pos_ = 0;
    }

    int factor() const { return L_; }

    // Writes L samples to outA, and to outB when it is not null.
    void process(double x, double* outA, double* outB) {
        // Double-written ring so the newest-first window is contiguous.
        pos_ = (pos_ == 0) ? taps_ - 1 : pos_ - 1;
        history_[(size_t)pos_] = x;
        history_[(size_t)(pos_ + taps_)] = x;
        const double* hist = &history_[(size_t)pos_]; // hist[k] = x[m-k]
        run(phasesA_, hist, outA);
        if (outB) run(phasesB_, hist, outB);
    }

private:
    void split(const std::vector<double>& proto, std::vector<double>& phases) const {
        const int n = (int)proto.size();
        phases.assign((size_t)(L_ * taps_), 0.0);
        for (int p = 0; p < L_; ++p)
            for (int k = 0; k < taps_; ++k) {
                const int idx = p + k * L_;
                phases[(size_t)(p * taps_ + k)] = (idx < n) ? proto[(size_t)idx] * (double)L_ : 0.0;
            }
    }

    void run(const std::vector<double>& phases, const double* hist, double* out) const {
        for (int p = 0; p < L_; ++p) {
            out[p] = dot(&phases[(size_t)(p * taps_)], hist, taps_);
        }
    }

    int L_ = 1;
    int taps_ = 1;
    std::vector<double> phasesA_, phasesB_;
    std::vector<double> history_;
    int pos_ = 0;
};

// ---------------------------------------------------------------------------
// Decimating FIR: push high-rate samples, compute an output every L-th one.
// ---------------------------------------------------------------------------
class DecimatingFir {
public:
    void setup(const std::vector<double>& h) {
        coeffs_ = h;
        n_ = (int)h.size();
        history_.assign((size_t)(2 * n_), 0.0);
        pos_ = 0;
    }

    void reset() {
        std::fill(history_.begin(), history_.end(), 0.0);
        pos_ = 0;
    }

    void push(double x) {
        pos_ = (pos_ == 0) ? n_ - 1 : pos_ - 1;
        history_[(size_t)pos_] = x;
        history_[(size_t)(pos_ + n_)] = x;
    }

    // Filter output at the most recently pushed sample.
    double compute() const {
        return dot(coeffs_.data(), &history_[(size_t)pos_], n_);
    }

private:
    std::vector<double> coeffs_;
    std::vector<double> history_;
    int n_ = 1;
    int pos_ = 0;
};

// ---------------------------------------------------------------------------
// Analog sections, discretised with the bilinear transform. Corner
// frequencies are prewarped; corners above 0.45 * fs are clamped so very low
// host rates (with a correspondingly lower converter rate) stay stable.
// ---------------------------------------------------------------------------
inline double prewarp(double fc, double fs) {
    const double f = std::min(fc, 0.45 * fs);
    return std::tan(kPi * f / fs);
}

// First-order lowpass: H(s) = 1 / (1 + s/wc)
class OnePoleLowpass {
public:
    void setup(double fc, double fs) {
        const double k = prewarp(fc, fs);
        b0_ = k / (1.0 + k);
        a1_ = (k - 1.0) / (1.0 + k);
        reset();
    }
    void reset() { x1_ = y1_ = 0.0; }
    double process(double x) {
        const double y = b0_ * (x + x1_) - a1_ * y1_;
        x1_ = x;
        y1_ = y;
        return y;
    }

private:
    double b0_ = 1.0, a1_ = 0.0, x1_ = 0.0, y1_ = 0.0;
};

// First-order highpass: H(s) = s / (s + wc). Used for the DC servo.
class OnePoleHighpass {
public:
    void setup(double fc, double fs) {
        retune(fc, fs);
        reset();
    }
    // Changes the corner without clearing the filter state.
    void retune(double fc, double fs) {
        const double k = prewarp(fc, fs);
        b0_ = 1.0 / (1.0 + k);
        a1_ = (k - 1.0) / (1.0 + k);
    }
    void reset() { x1_ = y1_ = 0.0; }
    double process(double x) {
        const double y = b0_ * (x - x1_) - a1_ * y1_;
        x1_ = x;
        y1_ = y;
        return y;
    }

private:
    double b0_ = 1.0, a1_ = 0.0, x1_ = 0.0, y1_ = 0.0;
};

// Second-order lowpass: H(s) = 1 / (s^2/wc^2 + s/(Q wc) + 1)
// (unity-gain Sallen-Key response).
class SecondOrderLowpass {
public:
    void setup(double fc, double q, double fs) {
        const double k = prewarp(fc, fs);
        const double k2 = k * k;
        const double norm = 1.0 / (1.0 + k / q + k2);
        b0_ = k2 * norm;
        b1_ = 2.0 * b0_;
        b2_ = b0_;
        a1_ = 2.0 * (k2 - 1.0) * norm;
        a2_ = (1.0 - k / q + k2) * norm;
        reset();
    }
    void reset() { z1_ = z2_ = 0.0; }
    double process(double x) {
        // Transposed direct form II
        const double y = b0_ * x + z1_;
        z1_ = b1_ * x - a1_ * y + z2_;
        z2_ = b2_ * x - a2_ * y;
        return y;
    }

private:
    double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0, a1_ = 0.0, a2_ = 0.0;
    double z1_ = 0.0, z2_ = 0.0;
};

} // namespace assemblage
