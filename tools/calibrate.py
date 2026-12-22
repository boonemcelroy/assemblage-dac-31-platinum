#!/usr/bin/env python3
"""Calibrates the PCM1704 model against the Burr-Brown K-grade data sheet.

Targets (PCM1704U-K, typ): THD+N 0.0008 % (-101.9 dB) at 0 dBFS and
0.006 % (-84.4 dB) at -20 dBFS, 1 kHz, 20 Hz - 20 kHz bandwidth.

    python3 tools/calibrate.py build/pcm1704_bench msbErr msbGlitch asym signGlitch noiseDb errExp midErr
"""

import os
import subprocess
import sys
import tempfile

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from measure import thdn, harmonics  # noqa: E402


def run(exe, level, params):
    with tempfile.TemporaryDirectory() as d:
        o = os.path.join(d, "o.f64")
        subprocess.run([exe, str(level), *params, o], check=True)
        x = np.fromfile(o, dtype=np.float64)
    seg = x[22050:22050 + 65536]
    seg = seg - seg.mean()
    return seg


def main():
    exe = sys.argv[1]
    params = sys.argv[2:9]
    for lvl, target in [(0.0, -101.9), (-20.0, -84.4), (-60.0, None)]:
        seg = run(exe, lvl, params)
        r, _ = thdn(seg, 1000)
        hs = harmonics(seg, 1000)
        amp = np.sqrt(2 * np.mean(seg ** 2))
        t = f"(target {target:.1f})" if target else ""
        print(f"{lvl:6.1f} dBFS: THD+N {r:7.1f} dB {t}; gain {20*np.log10(amp/10**(lvl/20)):+.3f} dB;"
              f" H2..H5 {', '.join(f'{h:.0f}' for h in hs)}")


if __name__ == "__main__":
    main()
