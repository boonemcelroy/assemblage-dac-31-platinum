#!/usr/bin/env python3
"""Assemblage DAC 3.1 Platinum emulation - measurement suite.

Generates test signals, runs them through the offline renderer and reports
the numbers a bench measurement of the real unit would give:
frequency response, THD+N vs level, noise floor, channel gain, linearity,
latency alignment and HDCD detection.

    python3 tools/measure.py build/assemblage_render [hdcd_test.wav]
"""

import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

FS = 44100


def write_wav(path, data, rate=FS, bits=32):
    data = np.atleast_2d(data)
    if data.shape[0] > data.shape[1]:
        data = data.T
    ch, n = data.shape
    inter = data.T.reshape(-1)
    if bits == 16:
        pcm = np.clip(np.round(inter * 32768.0), -32768, 32767).astype("<i2").tobytes()
        with wave.open(path, "wb") as w:
            w.setnchannels(ch)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(pcm)
        return
    # 32-bit float
    raw = inter.astype("<f4").tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF")
        f.write((36 + len(raw)).to_bytes(4, "little"))
        f.write(b"WAVEfmt ")
        f.write((16).to_bytes(4, "little"))
        f.write((3).to_bytes(2, "little"))
        f.write(ch.to_bytes(2, "little"))
        f.write(rate.to_bytes(4, "little"))
        f.write((rate * ch * 4).to_bytes(4, "little"))
        f.write((ch * 4).to_bytes(2, "little"))
        f.write((32).to_bytes(2, "little"))
        f.write(b"data")
        f.write(len(raw).to_bytes(4, "little"))
        f.write(raw)


def read_float_wav(path):
    with open(path, "rb") as f:
        b = f.read()
    ch = int.from_bytes(b[22:24], "little")
    data = np.frombuffer(b[44:], dtype="<f4")
    return data.reshape(-1, ch).T.astype(np.float64)


def render(exe, sig, rate=FS, bits=32):
    with tempfile.TemporaryDirectory() as d:
        i, o = os.path.join(d, "in.wav"), os.path.join(d, "out.wav")
        write_wav(i, sig, rate, bits)
        r = subprocess.run([exe, i, o], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(r.stderr)
        return read_float_wav(o), r.stderr.strip()


def bh7(n):
    # 7-term Blackman-Harris window (~-180 dB sidelobes)
    a = [0.27105140069342, -0.43329793923448, 0.21812299954311, -0.06592544638803,
         0.01081174209837, -0.00077658482522, 0.00001388721735]
    k = np.arange(n) / n * 2 * np.pi
    return sum(c * np.cos(i * k) for i, c in enumerate(a))


def thdn(x, f0, rate=FS):
    n = len(x)
    w = bh7(n)
    X = np.abs(np.fft.rfft(x * w)) ** 2
    freqs = np.fft.rfftfreq(n, 1 / rate)
    band = (freqs >= 20) & (freqs <= 20000)
    fund = band & (np.abs(freqs - f0) <= 12 * rate / n)
    p_f = X[fund].sum()
    p_r = X[band & ~fund].sum()
    return 10 * np.log10(p_r / p_f), p_f


def harmonics(x, f0, rate=FS, count=5):
    n = len(x)
    w = bh7(n)
    X = np.abs(np.fft.rfft(x * w)) ** 2
    freqs = np.fft.rfftfreq(n, 1 / rate)
    out = []
    for h in range(1, count + 1):
        sel = np.abs(freqs - h * f0) <= 12 * rate / n
        out.append(X[sel].sum())
    return [10 * np.log10(p / out[0]) for p in out[1:]]


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else "build/assemblage_render"
    sec = 3.0
    t = np.arange(int(FS * sec)) / FS
    ana = slice(int(FS * 0.5), int(FS * 0.5) + 65536)

    print("== Frequency response (impulse, 24-bit float input) ==")
    imp = np.zeros((2, FS))
    imp[:, FS // 2] = 0.5
    y, info = render(exe, imp)
    print("  renderer:", info)
    H = np.fft.rfft(y[0]) / np.fft.rfft(imp[0])
    f = np.fft.rfftfreq(FS, 1 / FS)
    for fq in [10, 20, 100, 1000, 5000, 10000, 15000, 18000, 20000, 21000, 22000]:
        k = int(round(fq))
        print(f"  {fq:6d} Hz: {20*np.log10(abs(H[k])):+8.4f} dB")
    peak = int(np.argmax(np.abs(y[0])))
    print(f"  impulse peak at sample {peak} (input at {FS//2}) -> residual latency {peak - FS//2} samples")

    print("\n== THD+N, 1 kHz, 20 Hz - 20 kHz ==")
    for lvl in [0.0, -1.0, -6.0, -20.0, -60.0]:
        a = 10 ** (lvl / 20)
        sig = np.vstack([a * np.sin(2 * np.pi * 1000 * t)] * 2)
        y, _ = render(exe, sig)
        r, pf = thdn(y[0][ana], 1000)
        rr, _ = thdn(y[1][ana], 1000)
        hs = harmonics(y[0][ana], 1000)
        print(f"  {lvl:6.1f} dBFS: THD+N L {r:7.1f} dB ({100*10**(r/20):.5f} %), R {rr:7.1f} dB;"
              f" H2..H5 {', '.join(f'{h:.0f}' for h in hs)} dB")

    print("\n== Gain at 1 kHz, -20 dBFS ==")
    a = 0.1
    sig = np.vstack([a * np.sin(2 * np.pi * 1000 * t)] * 2)
    y, _ = render(exe, sig)
    for c, name in enumerate("LR"):
        rms = np.sqrt(np.mean(y[c][ana] ** 2))
        print(f"  {name}: {20*np.log10(rms / (a / np.sqrt(2))):+.4f} dB")

    print("\n== Noise floor (digital silence) ==")
    y, _ = render(exe, np.zeros((2, int(FS * sec))))
    for c, name in enumerate("LR"):
        x = y[c][ana]
        X = np.fft.rfft(x * np.hanning(len(x)))
        fr = np.fft.rfftfreq(len(x), 1 / FS)
        band = (fr >= 20) & (fr <= 20000)
        pw = (np.abs(X[band]) ** 2).sum() / (np.sum(np.hanning(len(x)) ** 2) * len(x) / 2)
        snr = 10 * np.log10(pw / 0.5)
        hum = fr[band][np.argmax(np.abs(X[band]))]
        print(f"  {name}: noise {snr:.1f} dB re 0 dBFS sine (20-20k, unweighted); largest spur at {hum:.0f} Hz")

    print("\n== Linearity (1 kHz, 24-bit float) ==")
    for lvl in [-70, -80, -90, -100, -110]:
        a = 10 ** (lvl / 20)
        sig = np.vstack([a * np.sin(2 * np.pi * 1000 * t)] * 2)
        y, _ = render(exe, sig)
        x = y[0][ana]
        ref = np.sin(2 * np.pi * 1000 * t[ana])
        refc = np.cos(2 * np.pi * 1000 * t[ana])
        amp = np.hypot(2 * np.mean(x * ref), 2 * np.mean(x * refc))
        print(f"  {lvl:5d} dBFS -> {20*np.log10(amp):8.2f} dBFS (error {20*np.log10(amp/a):+.2f} dB)")

    if len(sys.argv) > 2:
        print("\n== HDCD ==")
        with tempfile.TemporaryDirectory() as d:
            o = os.path.join(d, "o.wav")
            r = subprocess.run([exe, sys.argv[2], o], capture_output=True, text=True)
            print(" ", r.stderr.strip())


if __name__ == "__main__":
    main()
