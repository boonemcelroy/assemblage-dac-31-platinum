// Assemblage DAC 3.1 Platinum emulation
// pcm1704_bench.cpp - bench test of a single PCM1704 model, the way the
// Burr-Brown data sheet measures it: 1 kHz sine at fs = 44.1 kHz, 8x
// oversampled 24-bit input words, output current brought back to 44.1 kHz.
//
//   pcm1704_bench <level dBFS> <msbErrLsb> <msbGlitchLsb> <asym> <signGlitch> <noiseDb> <errExp> <midErr> out.f64
//
// Writes the decimated output as raw float64 for tools/calibrate.py.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/dsp/Filters.h"
#include "../src/dsp/PCM1704.h"
#include "../src/dsp/Random.h"

using namespace assemblage;

int main(int argc, char** argv) {
    if (argc < 10) {
        std::fprintf(stderr, "usage: %s level msbErr msbGlitch asym signGlitch noiseDb errExp midErr out.f64\n", argv[0]);
        return 1;
    }
    const double level = std::atof(argv[1]);
    PCM1704Calibration cal;
    cal.msbErrorLsb = std::atof(argv[2]);
    cal.msbGlitchLsb = std::atof(argv[3]);
    cal.glitchAsymmetry = std::atof(argv[4]);
    cal.signGlitchLsb = std::atof(argv[5]);
    cal.noiseDbFs20k = std::atof(argv[6]);
    cal.errorExponent = std::atof(argv[7]);
    cal.midErrorLsb = std::atof(argv[8]);
    cal.gainErrorSigma = 0.0;
    cal.zeroErrorSigma = 0.0;

    const int L = 8;
    const double fs = 44100.0, conv = fs * L;
    PCM1704 chip;
    chip.build(0x1234, cal, conv);

    const int n = 44100 * 2;
    const double a = std::pow(10.0, level / 20.0);
    Rng dith(99);
    double prevU = 0.0;

    const auto h = designKaiserLowpass(1587, 0.5 * (0.4535 + 0.5) / L, kaiserBeta(140.0));
    DecimatingFir dec;
    dec.setup(h);

    std::vector<double> out;
    for (int i = 0; i < n * L; ++i) {
        const double x = a * std::sin(2.0 * kPi * 1000.0 * (double)i / conv);
        const double u = dith.uniformCentered();
        const double d = u - prevU;
        prevU = u;
        double q = std::floor(x * 8388608.0 + d + 0.5);
        q = std::fmin(8388607.0, std::fmax(-8388608.0, q));
        const double c = chip.convert((int32_t)q);
        dec.push(c);
        if (i % L == 0) out.push_back(dec.compute());
    }
    FILE* f = std::fopen(argv[9], "wb");
    std::fwrite(out.data(), sizeof(double), out.size(), f);
    std::fclose(f);
    return 0;
}
