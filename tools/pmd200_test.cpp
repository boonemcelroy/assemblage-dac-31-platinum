// Checks the PMD-200 model against the published figures it is built from:
// the filter responses, and HDCD filter switching that is exact to the sample
// and does not depend on the host's buffer size. Also checks that changing
// between the original and new filter sets is click-free.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "PMD200.h"

using assemblage::PMD200;

namespace {

bool allOk = true;

void report(bool ok, const char* what, double value, const char* unit) {
    std::printf("%s  %-58s %10.4f %s\n", ok ? "ok  " : "FAIL", what, value, unit);
    allOk = allOk && ok;
}

struct Rendered {
    std::vector<double> l, r;
};

Rendered run(double fs, const std::vector<double>& l, const std::vector<double>& r, int chunk,
             bool newFilters = true, int toggleAt = -1) {
    auto pmd = std::make_unique<PMD200>();
    pmd->setNewFilters(newFilters);
    pmd->prepare(fs);
    const int n = (int)l.size(), L = pmd->factor();
    Rendered out {std::vector<double>((size_t)(n * L)), std::vector<double>((size_t)(n * L))};
    for (int i = 0; i < n; i += chunk) {
        if (toggleAt >= i && toggleAt < i + chunk) pmd->setNewFilters(!newFilters);
        pmd->process(&l[(size_t)i], &r[(size_t)i], std::min(chunk, n - i), &out.l[(size_t)(i * L)], &out.r[(size_t)(i * L)]);
    }
    return out;
}

// Writes one HDCD "format B" packet: a 32-bit sync word, the command and its
// complement. It is scrambled as the encoder does it (bit = data ^ bit[-5] ^
// bit[-23]) and sent in the LSB.
constexpr int kPacketBits = 48;
void addPacket(std::vector<int>& bits, size_t at, int code) {
    const uint64_t word = (uint64_t)0x7e0fa006u << 16 | (uint64_t)(code << 8) | (uint64_t)(~code & 0xff);
    for (int k = 0; k < kPacketBits; ++k) {
        const size_t i = at + (size_t)k;
        bits[i] = (int)((word >> (kPacketBits - 1 - k)) & 1u) ^ bits[i - 5] ^ bits[i - 23];
    }
}

double responseDb(const std::vector<double>& h, double fs, int L, double f) {
    std::complex<double> s = 0.0, dc = 0.0;
    for (size_t i = 0; i < h.size(); ++i) {
        s += h[i] * std::polar(1.0, -2.0 * assemblage::kPi * f / (fs * L) * (double)i);
        dc += h[i];
    }
    return 20.0 * std::log10(std::abs(s) / std::abs(dc) + 1e-20);
}

double worst(const std::vector<double>& h, double fs, int L, double from, double to, bool ripple) {
    double w = ripple ? 0.0 : -400.0;
    for (int i = 0; i <= 400; ++i) {
        const double m = responseDb(h, fs, L, from + (to - from) * i / 400.0);
        w = std::max(w, ripple ? std::fabs(m) : m);
    }
    return w;
}

// A 24-bit impulse, so the HDCD decoder stays out of the way.
std::vector<double> mainImpulse(double fs) {
    std::vector<double> x(400, 0.0);
    x[100] = 0.25 + 1.0 / 8388608.0;
    return run(fs, x, x, 256).l;
}

} // namespace

int main() {
    // ---- Filter responses ----
    for (double fs : {44100.0, 48000.0}) {
        const auto h = mainImpulse(fs);
        std::printf("%.0f Hz\n", fs);
        report(worst(h, fs, 8, 0.0, 0.4535 * fs, true) <= 1e-4, "main filter ripple to 0.4535 fs", worst(h, fs, 8, 0.0, 0.4535 * fs, true), "dB");
        report(worst(h, fs, 8, 0.505 * fs, 4.0 * fs, false) < -120.0, "main filter stopband from 0.505 fs", worst(h, fs, 8, 0.505 * fs, 4.0 * fs, false), "dB");
    }
    for (double fs : {88200.0, 96000.0}) {
        const auto h = mainImpulse(fs);
        std::printf("%.0f Hz\n", fs);
        report(worst(h, fs, 4, 0.0, 0.341 * fs, true) <= 1e-4, "ripple to 0.341 fs", worst(h, fs, 4, 0.0, 0.341 * fs, true), "dB");
        report(worst(h, fs, 4, 0.0, 0.395 * fs, true) <= 5e-3, "ripple to 0.395 fs", worst(h, fs, 4, 0.0, 0.395 * fs, true), "dB");
        const double corner = responseDb(h, fs, 4, 0.441 * fs);
        report(std::fabs(corner + 3.0) < 0.1, "level at 0.441 fs", corner, "dB");
        report(worst(h, fs, 4, 0.538 * fs, 2.0 * fs, false) < -132.0, "stopband from 0.538 fs", worst(h, fs, 4, 0.538 * fs, 2.0 * fs, false), "dB");
    }

    // ---- HDCD transient filter ----
    // A click after a packet that calls for the transient filter (code 32),
    // against the same stream without the flag (code 0).
    std::puts("HDCD transient filter, 44100 Hz");
    const int n = 6000;
    auto stream = [&](int codeL, int codeR, int clickAt, int second) {
        std::vector<int> bl((size_t)n, 0), br((size_t)n, 0);
        addPacket(bl, 1000, codeL);
        addPacket(br, 1000, codeR);
        if (second >= 0) {
            addPacket(bl, 3000, second);
            addPacket(br, 3000, second);
        }
        std::vector<double> l((size_t)n), r((size_t)n);
        for (int i = 0; i < n; ++i) {
            const double tone = second >= 0 ? 2.0 * std::floor(4000.0 * std::sin(2.99 * i)) : 0.0; // about 21 kHz
            const double click = i == clickAt ? 8192.0 : 0.0;
            l[(size_t)i] = (tone + click + bl[(size_t)i]) / 32768.0;
            r[(size_t)i] = (tone + click + br[(size_t)i]) / 32768.0;
        }
        return std::make_pair(l, r);
    };
    auto clickOnly = [&](int code) {
        auto with = stream(code, code, 2000, -1), without = stream(code, code, -1, -1);
        auto a = run(44100.0, with.first, with.second, 256).l, b = run(44100.0, without.first, without.second, 256).l;
        for (size_t i = 0; i < a.size(); ++i) a[i] -= b[i];
        return std::vector<double>(a.begin() + 1990 * 8, a.begin() + 2190 * 8);
    };
    const auto h = clickOnly(32);
    report(worst(h, 44100.0, 8, 0.0, 16000.0, true) <= 1e-4, "ripple to 16 kHz", worst(h, 44100.0, 8, 0.0, 16000.0, true), "dB");
    const double at20k = responseDb(h, 44100.0, 8, 20000.0);
    report(at20k < -0.5 && at20k > -2.0, "level at 20 kHz (shows the filter is engaged)", at20k, "dB");
    report(worst(h, 44100.0, 8, 22050.0, 176400.0, false) < -118.0, "leak above 22.05 kHz", worst(h, 44100.0, 8, 22050.0, 176400.0, false), "dB");

    // ---- Switching ----
    // Flag on at 1000, off at 3000. A packet completes on its last sample.
    const auto on = stream(32, 32, -1, 0), off = stream(0, 0, -1, 0);
    const auto ref = run(44100.0, on.first, on.second, 256);
    double diff = 0.0;
    for (int chunk : {1, 17, 64, 100}) {
        const auto other = run(44100.0, on.first, on.second, chunk);
        for (size_t i = 0; i < ref.l.size(); ++i)
            diff = std::max({diff, std::fabs(ref.l[i] - other.l[i]), std::fabs(ref.r[i] - other.r[i])});
    }
    report(diff == 0.0, "difference between buffer sizes 1, 17, 64, 100 and 256", diff, "LSB");

    // The two streams differ by at most a few LSBs of hidden code, so a larger
    // difference marks the samples on which the transient filter is running.
    const auto plain = run(44100.0, off.first, off.second, 256);
    int first = -1, last = -1;
    for (int i = 0; i < n; ++i)
        for (int p = 0; p < 8; ++p)
            if (std::fabs(ref.l[(size_t)(i * 8 + p)] - plain.l[(size_t)(i * 8 + p)]) > 2000.0) {
                if (first < 0) first = i;
                last = i;
            }
    report(std::abs(first - 1047) <= 2, "transient filter starts at sample", first, "(1047)");
    report(std::abs(last - 3046) <= 2, "transient filter ends at sample", last, "(3046)");

    // ---- Switching between the original and new filter sets ----
    // Mid-stream on a 1 kHz tone, which both sets pass unchanged, any click
    // would show as a difference from the unswitched output.
    std::puts("Original and new filter sets");
    for (double fs : {44100.0, 96000.0, 192000.0}) {
        std::vector<double> x((size_t)(8 * 1024));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin(2.0 * assemblage::kPi * 1000.0 * (double)i / fs);
        const auto oldOut = run(fs, x, x, 256, false).l;
        double click = 0.0;
        for (bool start : {false, true}) {
            const auto switched = run(fs, x, x, 256, start, 4096).l;
            for (size_t i = oldOut.size() / 4; i < oldOut.size(); ++i) click = std::max(click, std::fabs(switched[i] - oldOut[i]));
        }
        const double clickDb = 20.0 * std::log10(click / 8388608.0 + 1e-20);
        std::printf("%.0f Hz\n", fs);
        report(clickDb < -110.0, "largest disturbance when switching", clickDb, "dBFS");
    }
    {
        // A tone in the top octave shows that the switch does select a filter.
        const double fs = 96000.0, f = 0.46 * fs;
        std::vector<double> x(8192);
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin(2.0 * assemblage::kPi * f * (double)i / fs);
        auto level = [](const std::vector<double>& y, size_t from) {
            double e = 0.0;
            for (size_t i = from; i < from + 4096; ++i) e += y[i] * y[i];
            return 10.0 * std::log10(e);
        };
        const auto toNew = run(fs, x, x, 256, false, 4096).l, toOld = run(fs, x, x, 256, true, 4096).l;
        const double down = level(toNew, 28000) - level(toNew, 8000), up = level(toOld, 28000) - level(toOld, 8000);
        report(down < -5.0, "44.2 kHz level change, original to new", down, "dB");
        report(std::fabs(up + down) < 0.01, "44.2 kHz level change, new to original", up, "dB");
    }

    std::puts(allOk ? "PASS" : "FAIL");
    return allOk ? 0 : 1;
}
