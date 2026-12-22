// Constructs the unit and runs audio through it at every supported rate
// family, as a host does when it opens the plugin. Exits non-zero if the
// output is not finite or no signal comes through.

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "AssemblageDAC.h"

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::puts("construct");
    auto dac = std::make_unique<assemblage::AssemblageDAC>();
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        std::printf("run at %.0f Hz\n", rate);
        dac->prepare(rate);
        std::vector<float> left(512), right(512);
        double peak = 0.0;
        for (int block = 0; block < 20; ++block) {
            for (int i = 0; i < 512; ++i)
                left[(size_t)i] = right[(size_t)i] =
                    (float)(0.5 * std::sin(2.0 * 3.14159265358979 * 1000.0 * (block * 512 + i) / rate));
            float* channels[2] = {left.data(), right.data()};
            dac->process(channels, 2, 512);
            for (int i = 0; i < 512; ++i) {
                if (!std::isfinite(left[(size_t)i]) || !std::isfinite(right[(size_t)i])) {
                    std::puts("FAIL: output is not finite");
                    return 1;
                }
                peak = std::fmax(peak, std::fabs(left[(size_t)i]));
            }
        }
        std::printf("  peak %.4f\n", peak);
        if (peak < 0.45 || peak > 0.55) {
            std::puts("FAIL: a 0.5 sine should come out near 0.5");
            return 1;
        }
    }
    // The mains simulation must give the same supply on every platform.
    const double expected = 0.149337;
    const double ripple = assemblage::PowerSupply::rawRipplePeakToPeak();
    std::printf("reservoir ripple %.6f V p-p\n", ripple);
    if (std::fabs(ripple - expected) > 0.01 * expected) {
        std::puts("FAIL: power-supply simulation differs from the reference");
        return 1;
    }
    std::puts("PASS");
    return 0;
}
