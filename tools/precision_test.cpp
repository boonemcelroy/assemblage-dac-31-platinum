// Proves that detail far below the 24th bit survives the whole chain.
//
// The unit's noise comes from fixed seeds, so two runs share it exactly.
// Running once without and once with a tiny test tone and subtracting leaves
// only what the chain did to the tone. Any rounding on the way to 24 bits (or
// less) would erase or badly distort it.

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "AssemblageDAC.h"

namespace {

constexpr double kTwoPi = 6.283185307179586;

std::vector<double> render(double rate, double bias, double amplitude, bool newFilters) {
    auto dac = std::make_unique<assemblage::AssemblageDAC>();
    dac->setNewFilters(newFilters);
    dac->prepare(rate);
    std::vector<double> out;
    const int block = 256, blocks = 80;
    for (int b = 0; b < blocks; ++b) {
        std::vector<double> l((size_t)block);
        for (int i = 0; i < block; ++i)
            l[(size_t)i] = bias + amplitude * std::sin(kTwoPi * 1000.0 * (b * block + i) / rate);
        auto r = l;
        double* channels[2] = {l.data(), r.data()};
        dac->process(channels, 2, block);
        out.insert(out.end(), l.begin(), l.end());
    }
    return out;
}

bool check(double rate, int bits, bool newFilters) {
    // Peak of the tone = one step of a <bits>-bit word. The bias keeps the
    // ladder on one code so its (intended) bit errors do not enter the test.
    const double amplitude = std::ldexp(1.0, 1 - bits);
    const double lsb = 1.0 / (8388608.0 * 0.5 * assemblage::PMD200::kHeadroom);
    const double bias = 1000.5 * lsb;
    const auto quiet = render(rate, bias, 0.0, newFilters), tone = render(rate, bias, amplitude, newFilters);

    // Least-squares fit of the tone to the second half of the difference.
    double ss = 0, sc = 0, energy = 0;
    const size_t start = quiet.size() / 2, period = (size_t)std::lround(rate / 100.0);
    const size_t n = (quiet.size() - start) / period * period;
    for (size_t i = start; i < start + n; ++i) {
        const double d = tone[i] - quiet[i], ph = kTwoPi * 1000.0 * (double)i / rate;
        ss += d * std::sin(ph);
        sc += d * std::cos(ph);
        energy += d * d;
    }
    const double fitted = 2.0 * std::hypot(ss, sc) / (double)n;
    const double residue = std::sqrt(std::fmax(0.0, energy / (double)n - fitted * fitted / 2.0));
    const double gainDb = 20.0 * std::log10(fitted / amplitude + 1e-30);
    const double errorDb = 20.0 * std::log10(residue / (fitted / std::sqrt(2.0) + 1e-30) + 1e-30);
    const bool ok = std::fabs(gainDb) < 0.2 && errorDb < -40.0;
    std::printf("%s  %6.0f Hz  %s filters  tone at the last bit of %d-bit audio: gain %+.2f dB, error %.0f dB\n", ok ? "ok  " : "FAIL",
                rate, newFilters ? "new" : "old", bits, gainDb, errorDb);
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    for (double rate : {44100.0, 96000.0, 192000.0})
        for (int bits : {24, 28, 32})
            for (bool newFilters : {false, true}) ok = check(rate, bits, newFilters) && ok;
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
