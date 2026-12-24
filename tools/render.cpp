// Assemblage DAC 3.1 Platinum emulation
// render.cpp - offline renderer: runs a WAV file through the emulated unit.
//
//   assemblage_render input.wav output.wav [new] [quiet]
//
// "new" selects the new PMD-200 filters, "quiet" turns the unit's noise off.
//
// Reads 16/24/32-bit PCM or 32-bit float WAV (mono or stereo), writes a
// 32-bit float WAV with the plugin's latency removed. Used for listening
// tests and for the measurement suite in tools/measure.py.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/dsp/AssemblageDAC.h"

namespace {

struct Wav {
    int channels = 0;
    int rate = 0;
    std::vector<std::vector<float>> data;
};

uint32_t rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t rd16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool readWav(const char* path, Wav& w) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::vector<unsigned char> buf;
    unsigned char tmp[65536];
    size_t got;
    while ((got = std::fread(tmp, 1, sizeof(tmp), f)) > 0) buf.insert(buf.end(), tmp, tmp + got);
    std::fclose(f);
    if (buf.size() < 12 || std::memcmp(buf.data(), "RIFF", 4) || std::memcmp(buf.data() + 8, "WAVE", 4)) return false;

    int format = 0, bits = 0;
    size_t pos = 12;
    const unsigned char* pcm = nullptr;
    size_t pcmBytes = 0;
    while (pos + 8 <= buf.size()) {
        const uint32_t size = rd32(&buf[pos + 4]);
        const unsigned char* body = &buf[pos + 8];
        if (!std::memcmp(&buf[pos], "fmt ", 4)) {
            format = rd16(body);
            w.channels = rd16(body + 2);
            w.rate = (int)rd32(body + 4);
            bits = rd16(body + 14);
            if (format == 0xFFFE && size >= 40) format = rd16(body + 24);
        } else if (!std::memcmp(&buf[pos], "data", 4)) {
            pcm = body;
            pcmBytes = std::min<size_t>(size, buf.size() - (pos + 8));
        }
        pos += 8 + size + (size & 1);
    }
    if (!pcm || w.channels < 1) return false;

    const int bytes = bits / 8;
    const size_t frames = pcmBytes / (size_t)(bytes * w.channels);
    w.data.assign((size_t)w.channels, std::vector<float>(frames));
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < w.channels; ++c) {
            const unsigned char* s = pcm + (i * (size_t)w.channels + (size_t)c) * (size_t)bytes;
            float v = 0.f;
            if (format == 3 && bits == 32) {
                std::memcpy(&v, s, 4);
            } else if (format == 1 && bits == 16) {
                v = (float)(int16_t)rd16(s) / 32768.f;
            } else if (format == 1 && bits == 24) {
                int32_t x = (int32_t)((uint32_t)s[0] << 8 | (uint32_t)s[1] << 16 | (uint32_t)s[2] << 24) >> 8;
                v = (float)((double)x / 8388608.0);
            } else if (format == 1 && bits == 32) {
                v = (float)((double)(int32_t)rd32(s) / 2147483648.0);
            } else {
                return false;
            }
            w.data[(size_t)c][i] = v;
        }
    return true;
}

void wr32(FILE* f, uint32_t v) { std::fwrite(&v, 4, 1, f); }
void wr16(FILE* f, uint16_t v) { std::fwrite(&v, 2, 1, f); }

bool writeWavFloat(const char* path, const Wav& w) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const uint32_t frames = (uint32_t)w.data[0].size();
    const uint32_t dataBytes = frames * (uint32_t)w.channels * 4;
    std::fwrite("RIFF", 1, 4, f);
    wr32(f, 36 + dataBytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    wr32(f, 16);
    wr16(f, 3);
    wr16(f, (uint16_t)w.channels);
    wr32(f, (uint32_t)w.rate);
    wr32(f, (uint32_t)w.rate * (uint32_t)w.channels * 4);
    wr16(f, (uint16_t)(w.channels * 4));
    wr16(f, 32);
    std::fwrite("data", 1, 4, f);
    wr32(f, dataBytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < w.channels; ++c) std::fwrite(&w.data[(size_t)c][i], 4, 1, f);
    std::fclose(f);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s input.wav output.wav [new] [quiet]\n", argv[0]);
        return 1;
    }
    Wav in;
    if (!readWav(argv[1], in)) {
        std::fprintf(stderr, "could not read %s (16/24/32-bit PCM or 32-bit float WAV)\n", argv[1]);
        return 1;
    }
    const int chans = std::min(in.channels, 2);

    assemblage::AssemblageDAC dac;
    for (int a = 3; a < argc; ++a) {
        if (!std::strcmp(argv[a], "new")) dac.setNewFilters(true);
        else if (!std::strcmp(argv[a], "quiet")) dac.setNoise(false);
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[a]);
            return 1;
        }
    }
    dac.prepare((double)in.rate);
    const int latency = dac.latencySamples();
    const size_t frames = in.data[0].size();

    // Feed the file plus latency worth of silence, drop the first `latency` outputs.
    const size_t total = frames + (size_t)latency;
    std::vector<std::vector<float>> work((size_t)chans, std::vector<float>(total, 0.f));
    for (int c = 0; c < chans; ++c) std::copy(in.data[(size_t)c].begin(), in.data[(size_t)c].end(), work[(size_t)c].begin());

    const auto t0 = std::chrono::steady_clock::now();
    const int block = 512;
    for (size_t s = 0; s < total; s += block) {
        const int n = (int)std::min<size_t>(block, total - s);
        float* ptrs[2] = {work[0].data() + s, chans > 1 ? work[1].data() + s : nullptr};
        dac.process(ptrs, chans, n);
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    Wav out;
    out.channels = chans;
    out.rate = in.rate;
    out.data.assign((size_t)chans, std::vector<float>(frames));
    for (int c = 0; c < chans; ++c)
        std::copy(work[(size_t)c].begin() + latency, work[(size_t)c].end(), out.data[(size_t)c].begin());
    if (!writeWavFloat(argv[2], out)) {
        std::fprintf(stderr, "could not write %s\n", argv[2]);
        return 1;
    }
    std::fprintf(stderr, "%s: %zu frames @ %d Hz, %dx oversampling, latency %d, HDCD %s, %.2fx realtime\n",
                 argv[2], frames, in.rate, dac.oversampling(), latency, dac.hdcdActive() ? "active" : "off",
                 (double)frames / in.rate / secs);
    return 0;
}
