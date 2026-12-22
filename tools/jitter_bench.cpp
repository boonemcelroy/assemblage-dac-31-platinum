// Assemblage DAC 3.1 Platinum emulation
// jitter_bench.cpp - measures the recovered-clock jitter of the dual-PLL
// model: rms timing error over 30 s of random 16-bit program, total and
// above 10 Hz / 100 Hz.  usage: jitter_bench [pll2NaturalHz]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/dsp/ClockPLL.h"
using namespace assemblage;
int main(int argc, char** argv) {
    ClockPLLParams p;
    if (argc > 1) p.pll2NaturalHz = std::atof(argv[1]);
    const double fs = 44100.0;
    ClockPLL pll;
    pll.prepare(fs, 8, 7, p);
    Rng r(3);
    const int n = (int)(fs * 30);
    std::vector<double> t((size_t)n);
    for (int i = 0; i < n; ++i) {
        const int32_t l = (int32_t)(r.next() & 0xFFFF) << 8, rr = (int32_t)(r.next() & 0xFFFF) << 8;
        pll.frame(l, rr);
        t[(size_t)i] = pll.conversion();
    }
    auto rmsHp = [&](double fc) {
        OnePoleHighpass h1, h2;
        h1.setup(fc, fs); h2.setup(fc, fs);
        double s = 0; int c = 0;
        for (int i = 0; i < n; ++i) { double y = h2.process(h1.process(t[(size_t)i])); if (i > fs * 5) { s += y * y; ++c; } }
        return std::sqrt(s / c);
    };
    std::printf("fn %.1f Hz: jitter rms >1 Hz %.2f ps, >10 Hz %.2f ps, >100 Hz %.2f ps\n", p.pll2NaturalHz,
                rmsHp(1.0) * 1e12, rmsHp(10.0) * 1e12, rmsHp(100.0) * 1e12);
    return 0;
}
