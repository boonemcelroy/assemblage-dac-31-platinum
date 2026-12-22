// Assemblage DAC 3.1 Platinum emulation
// unit_report.cpp - prints the part values of the emulated unit (the
// "serial number" defined by its fixed seeds): selected PCM1704s, per-leg
// filter corners from the actual Caddock / film-cap values, noise figures,
// power-supply and clock figures.
#include <cstdio>
#include "../src/dsp/AssemblageDAC.h"
using namespace assemblage;
int main() {
    AssemblageDAC dac;
    dac.prepare(44100.0);
    std::printf("PCM1704U-K batch median linearity score %.2f LSB\n", dac.batchMedianScore());
    const char* names[2] = {"L", "R"};
    const char* legs[2] = {"+", "-"};
    for (int ch = 0; ch < 2; ++ch)
        for (int l = 0; l < 2; ++l) {
            const auto& g = dac.leg(ch, l);
            std::printf("%s%s: chip #%02d (score %.2f LSB) | Rf %.1f ohm, I/V pole %.1f kHz, NG %.2f, I/V white %.1f nV/rtHz | "
                        "RC %.1f kHz | SK %.1f kHz Q %.3f | servo %.3f Hz\n",
                        names[ch], legs[l], dac.selectedChip(ch, l), dac.chipScore(ch, l), g.rfValue(), g.ivPoleHz() / 1e3,
                        g.noiseGain(), g.ivWhiteDensity() * 1e9, g.rcPoleHz() / 1e3, g.skFc() / 1e3, g.skQ(), g.servoHz());
        }
    std::printf("PSU: raw ripple %.1f mV p-p (-15 V reservoir), %.2f uV rms at the op-amp pins, rail Z %.1f mOhm\n",
                PowerSupply::rawRipplePeakToPeak() * 1e3, PowerSupply::opampRippleRms() * 1e6, 0.0);
    return 0;
}
