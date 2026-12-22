// Assemblage DAC 3.1 Platinum emulation
// psu_bench.cpp - runs the power-supply simulation and prints its key
// figures (used for docs/COMPONENTS.md).
#include <chrono>
#include <cmath>
#include <cstdio>
#include "../src/dsp/PowerSupply.h"
using namespace assemblage;
int main(int argc, char** argv) {
    const auto t0 = std::chrono::steady_clock::now();
    RectifierParams p;
    p.loadCurrent = 0.105;
    double dc = 0.0;
    auto raw = RectifierSim::run(p, dc);
    double mn = 1e9, mx = -1e9;
    for (double v : raw) { mn = std::fmin(mn, v); mx = std::fmax(mx, v); }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("rectifier (-15 V rail, 105 mA): DC %.3f V, ripple %.1f mV p-p, sim %.2f s\n", dc, (mx - mn) * 1e3, secs);
    PowerSupply psu;
    psu.prepare(352800.0, 1);
    std::printf("ripple at op-amp pins: %.3f uV rms; rail impedance @100 Hz %.2f mOhm\n",
                PowerSupply::opampRippleRms() * 1e6, psu.railImpedance() * 1e3);
    if (argc > 1) {
        FILE* f = std::fopen(argv[1], "w");
        for (double v : raw) std::fprintf(f, "%.9f\n", v);
        std::fclose(f);
    }
    return 0;
}
