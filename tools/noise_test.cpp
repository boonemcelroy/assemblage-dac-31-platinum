// Checks the noise control: with the noise off, digital silence comes out
// silent and music differs from the noisy unit by nothing but the noise; and
// switching is click-free and leaves no trace once the noise is back on.
//
// The noise comes from fixed seeds, so two runs share it exactly and can be
// subtracted from each other.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

#include "AssemblageDAC.h"

namespace {

constexpr double kTwoPi = 6.283185307179586;
bool allOk = true;

void report(bool ok, const char* what, double value, const char* unit) {
    std::printf("%s  %-62s %8.2f %s\n", ok ? "ok  " : "FAIL", what, value, unit);
    allOk = allOk && ok;
}

double db(double ratio) { return 20.0 * std::log10(ratio + 1e-30); }

// Left output for one second of in(i); the control is on(i) at each block.
std::vector<double> render(double rate, const std::function<double(int)>& in, const std::function<bool(int)>& on) {
    auto dac = std::make_unique<assemblage::AssemblageDAC>();
    dac->setNoise(on(0));
    dac->prepare(rate);
    std::vector<double> out;
    const int block = 256, blocks = (int)(rate / block);
    for (int b = 0; b < blocks; ++b) {
        std::vector<double> l((size_t)block);
        for (int i = 0; i < block; ++i) l[(size_t)i] = in(b * block + i);
        auto r = l;
        double* channels[2] = {l.data(), r.data()};
        dac->setNoise(on(b * block));
        dac->process(channels, 2, block);
        out.insert(out.end(), l.begin(), l.end());
    }
    return out;
}

std::vector<double> difference(const std::vector<double>& a, const std::vector<double>& b) {
    std::vector<double> d(a.size());
    for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i];
    return d;
}

// RMS from sample `from` on, relative to a full-scale sine.
double rmsDb(const std::vector<double>& x, size_t from) {
    double mean = 0.0, sum = 0.0;
    const double n = (double)(x.size() - from);
    for (size_t i = from; i < x.size(); ++i) mean += x[i] / n;
    for (size_t i = from; i < x.size(); ++i) sum += (x[i] - mean) * (x[i] - mean);
    return db(std::sqrt(2.0 * sum / n));
}

double peakDb(const std::vector<double>& x, size_t from, size_t to) {
    double p = 0.0;
    for (size_t i = from; i < to; ++i) p = std::fmax(p, std::fabs(x[i]));
    return db(p);
}

// Level of the sine at f in x, from sample `from` on.
double toneDb(const std::vector<double>& x, size_t from, double f, double rate) {
    double s = 0.0, c = 0.0;
    for (size_t i = from; i < x.size(); ++i) {
        s += x[i] * std::sin(kTwoPi * f * (double)i / rate);
        c += x[i] * std::cos(kTwoPi * f * (double)i / rate);
    }
    return db(2.0 * std::hypot(s, c) / (double)(x.size() - from));
}

void check(double rate) {
    std::printf("%.0f Hz\n", rate);
    const auto always = [](int) { return true; };
    const auto never = [](int) { return false; };
    const auto silence = [](int) { return 0.0; };
    const auto music = [rate](int i) {
        const double t = (double)i / rate;
        return 0.3 * std::sin(kTwoPi * 100.0 * t) + 0.2 * std::sin(kTwoPi * 1000.0 * t) + 0.1 * std::sin(kTwoPi * 7000.0 * t);
    };
    const size_t settled = (size_t)(rate / 4);

    const auto hiss = render(rate, silence, always);
    const double noiseLevel = rmsDb(hiss, settled);
    report(noiseLevel > -115.0 && noiseLevel < -100.0, "silence in, noise on", noiseLevel, "dBFS");
    const double offLevel = rmsDb(render(rate, silence, never), settled);
    report(offLevel < -180.0, "silence in, noise off", offLevel, "dBFS");

    // What the control removes from music must be the noise and nothing else.
    const auto loud = render(rate, music, always), clean = render(rate, music, never);
    const auto removed = difference(loud, clean);
    const double removedLevel = rmsDb(removed, settled);
    report(std::fabs(removedLevel - noiseLevel) < 1.0, "removed from music, relative to the noise alone", removedLevel - noiseLevel, "dB");
    double worst = -400.0;
    for (double f : {100.0, 1000.0, 7000.0, 200.0, 300.0, 2000.0, 3000.0, 6000.0, 8000.0})
        worst = std::fmax(worst, toneDb(removed, settled, f, rate));
    report(worst < -135.0, "largest trace of the music or its harmonics in that", worst, "dBFS");

    // Off for the middle part, then on again.
    const int offAt = (int)(rate * 0.3), onAt = (int)(rate * 0.5);
    const auto switched = render(rate, music, [&](int i) { return i < offAt || i >= onAt; });
    const auto change = difference(switched, loud);
    const double before = peakDb(change, 0, (size_t)offAt);
    report(before < -400.0, "change before switching (exact match reads -600)", before, "dBFS");
    const double click = peakDb(change, (size_t)offAt, change.size()), hissPeak = peakDb(hiss, settled, hiss.size());
    report(click < hissPeak + 3.0, "switching disturbance, relative to the noise's own peaks", click - hissPeak, "dB");
    const double after = peakDb(change, (size_t)(rate * 0.8), change.size());
    report(after < -140.0, "left over 0.3 s after switching back on", after, "dBFS");
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    for (double rate : {44100.0, 96000.0, 192000.0}) check(rate);
    std::puts(allOk ? "PASS" : "FAIL");
    return allOk ? 0 : 1;
}
