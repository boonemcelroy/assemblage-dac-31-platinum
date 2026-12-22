// Assemblage DAC 3.1 Platinum emulation
// Random.h - deterministic random sources.
//
// Every "random" property of the emulated unit (resistor tolerances, PCM1704
// ladder errors, noise, jitter) comes from fixed seeds, so every instance of
// the plugin is the same physical unit, serial number and all.

#pragma once

#include <cmath>
#include <cstdint>

namespace assemblage {

// xoshiro256** by Blackman & Vigna (public domain algorithm).
class Rng {
public:
    explicit Rng(uint64_t seed = 0x5F31A55E3B1A6E01ull) { reseed(seed); }

    void reseed(uint64_t seed) {
        // splitmix64 to expand the seed into the state
        for (auto& s : state_) {
            seed += 0x9E3779B97F4A7C15ull;
            uint64_t z = seed;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            s = z ^ (z >> 31);
        }
        haveSpare_ = false;
    }

    uint64_t next() {
        const uint64_t result = rotl(state_[1] * 5, 7) * 9;
        const uint64_t t = state_[1] << 17;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = rotl(state_[3], 45);
        return result;
    }

    // Uniform in [0, 1)
    double uniform() { return (double)(next() >> 11) * (1.0 / 9007199254740992.0); }

    // Uniform in [-0.5, 0.5)
    double uniformCentered() { return uniform() - 0.5; }

    // Standard normal (Box-Muller, polar form)
    double gaussian() {
        if (haveSpare_) {
            haveSpare_ = false;
            return spare_;
        }
        double u, v, s;
        do {
            u = 2.0 * uniform() - 1.0;
            v = 2.0 * uniform() - 1.0;
            s = u * u + v * v;
        } while (s >= 1.0 || s <= 0.0);
        const double m = std::sqrt(-2.0 * std::log(s) / s);
        spare_ = v * m;
        haveSpare_ = true;
        return u * m;
    }

    // Fast approximately-normal deviate for noise sources: sum of four
    // 16-bit uniforms from one 64-bit draw (Irwin-Hall), scaled to unit
    // variance. Spectrally white; ~1/10 the cost of gaussian().
    double fastGaussian() {
        const uint64_t r = next();
        const double s = (double)(r & 0xFFFF) + (double)((r >> 16) & 0xFFFF) +
                         (double)((r >> 32) & 0xFFFF) + (double)(r >> 48);
        // mean 4 * 32767.5, variance 4 * (65536^2 - 1) / 12
        return (s - 131070.0) * (1.0 / 37837.2);
    }

private:
    static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

    uint64_t state_[4] {};
    double spare_ = 0.0;
    bool haveSpare_ = false;
};

} // namespace assemblage
