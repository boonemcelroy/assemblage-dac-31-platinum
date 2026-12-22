// Loads the built VST3 the way a DAW does, plays audio through it and checks
// that the same level comes out, at every common sample rate, block size and
// for 16-bit as well as float material. Also reports how fast it runs.
//
//   host_test <path to .vst3>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>

namespace {

struct Case {
    double rate;
    int block;
    int channels;
    bool sixteenBit;
    bool restart; // stop and start the transport half way, as DAWs do
};

bool run(juce::AudioPluginFormatManager& formats, const juce::PluginDescription& desc, const Case& c) {
    juce::String error;
    auto plugin = formats.createPluginInstance(desc, c.rate, c.block, error);
    if (plugin == nullptr) {
        std::printf("FAIL: could not open: %s\n", error.toRawUTF8());
        return false;
    }

    const auto set = c.channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(set);
    layout.outputBuses.add(set);
    if (!plugin->setBusesLayout(layout)) {
        std::printf("FAIL: %d-channel layout refused\n", c.channels);
        return false;
    }
    plugin->enableAllBuses();
    plugin->prepareToPlay(c.rate, c.block);

    juce::AudioBuffer<float> buffer(c.channels, c.block);
    juce::MidiBuffer midi;
    const int blocks = juce::jmax(8, (int)(c.rate * 1.0 / c.block));
    double in = 0.0, out = 0.0, seconds = 0.0;
    for (int b = 0; b < blocks; ++b) {
        if (c.restart && b == blocks / 2) {
            plugin->releaseResources();
            plugin->prepareToPlay(c.rate, c.block);
        }
        for (int i = 0; i < c.block; ++i) {
            double x = 0.25 * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * ((double)b * c.block + i) / c.rate);
            if (c.sixteenBit) x = std::nearbyint(x * 32768.0) / 32768.0;
            for (int ch = 0; ch < c.channels; ++ch) buffer.setSample(ch, i, (float)x);
            if (b >= blocks * 3 / 4) in += x * x;
        }
        const auto start = std::chrono::steady_clock::now();
        plugin->processBlock(buffer, midi);
        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (b >= blocks * 3 / 4)
            for (int i = 0; i < c.block; ++i) {
                const double y = buffer.getSample(c.channels - 1, i);
                out += y * y;
            }
    }
    plugin->releaseResources();

    const double gain = 10.0 * std::log10(out / in + 1e-30);
    const double speed = (double)blocks * c.block / c.rate / seconds;
    const bool ok = std::isfinite(gain) && std::fabs(gain) < 0.5;
    std::printf("%s  %6.0f Hz  block %4d  %d ch  %s%s  gain %+.2f dB  %.1fx real time\n", ok ? "ok  " : "FAIL", c.rate,
                c.block, c.channels, c.sixteenBit ? "16-bit" : "float ", c.restart ? "  restarted" : "", gain, speed);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::puts("usage: host_test <plugin.vst3>");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioPluginFormatManager formats;
    formats.addFormat(std::make_unique<juce::VST3PluginFormat>());

    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile(found, juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getFullPathName());
    if (found.isEmpty()) {
        std::puts("FAIL: no plugin found in that file");
        return 1;
    }

    const Case cases[] = {
        {44100, 512, 2, false, false},  {44100, 512, 2, true, false},  {44100, 512, 1, true, false},
        {44100, 64, 2, false, true},    {48000, 480, 2, false, false}, {48000, 512, 2, true, true},
        {88200, 1024, 2, false, false}, {96000, 1024, 2, false, true}, {176400, 512, 2, false, false},
        {192000, 2048, 2, false, false}, {352800, 512, 2, false, false}, {384000, 4096, 2, false, false},
    };
    bool ok = true;
    for (const auto& c : cases) ok = run(formats, *found[0], c) && ok;
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
