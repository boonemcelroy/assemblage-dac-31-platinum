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
    int inputs, outputs;
    bool sixteenBit;
    bool doublePrecision;
    bool restart; // stop and start the transport half way, as DAWs do
};

template <typename Sample>
bool run(juce::AudioPluginFormatManager& formats, const juce::PluginDescription& desc, const Case& c) {
    juce::String error;
    auto plugin = formats.createPluginInstance(desc, c.rate, c.block, error);
    if (plugin == nullptr) {
        std::printf("FAIL: could not open: %s\n", error.toRawUTF8());
        return false;
    }

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::canonicalChannelSet(c.inputs));
    layout.outputBuses.add(juce::AudioChannelSet::canonicalChannelSet(c.outputs));
    if (!plugin->setBusesLayout(layout)) {
        std::printf("FAIL: %d in, %d out layout refused\n", c.inputs, c.outputs);
        return false;
    }
    plugin->enableAllBuses();
    if (c.doublePrecision) {
        if (!plugin->supportsDoublePrecisionProcessing()) {
            std::puts("FAIL: 64-bit processing not supported");
            return false;
        }
        plugin->setProcessingPrecision(juce::AudioProcessor::doublePrecision);
    }
    // The controls must be there, and must survive a save and reload.
    const auto findControl = [&](const char* name) -> juce::AudioProcessorParameter* {
        for (auto* p : plugin->getParameters())
            if (p->getName(64) == name) return p;
        return nullptr;
    };
    auto* filters = findControl("New PMD-200 Filters");
    if (filters == nullptr || filters->getValue() > 0.5f) {
        std::puts("FAIL: no filter control, or it does not start on the original filters");
        return false;
    }
    auto* noise = findControl("Noise");
    if (noise == nullptr || noise->getValue() < 0.5f) {
        std::puts("FAIL: no noise control, or it does not start switched on");
        return false;
    }
    plugin->prepareToPlay(c.rate, c.block);

    juce::AudioBuffer<Sample> buffer(c.outputs, c.block);
    juce::MidiBuffer midi;
    const int blocks = juce::jmax(8, (int)(c.rate * 1.0 / c.block));
    double in = 0.0, out = 0.0, seconds = 0.0;
    int samples = 0, on24BitGrid = 0;
    for (int b = 0; b < blocks; ++b) {
        if (c.restart && b == blocks / 2) {
            plugin->releaseResources();
            plugin->prepareToPlay(c.rate, c.block);
        }
        for (int i = 0; i < c.block; ++i) {
            double x = 0.25 * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * ((double)b * c.block + i) / c.rate);
            if (c.sixteenBit) x = std::nearbyint(x * 32768.0) / 32768.0;
            for (int ch = 0; ch < c.outputs; ++ch) buffer.setSample(ch, i, ch < c.inputs ? (Sample)x : (Sample)0);
            if (b >= blocks * 3 / 4) in += x * x;
        }
        if (b == blocks / 3) filters->setValue(1.f); // the rest plays through the new filters
        if (b == blocks / 2) noise->setValue(0.f);       // and from here without the noise
        const auto start = std::chrono::steady_clock::now();
        plugin->processBlock(buffer, midi);
        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (b >= blocks * 3 / 4)
            for (int i = 0; i < c.block; ++i) {
                const double y = buffer.getSample(c.outputs - 1, i);
                out += y * y;
                // Output rounded to 24 bits or fewer would always land here.
                const double steps = y * 8388608.0;
                ++samples;
                if (juce::exactlyEqual(steps, std::floor(steps))) ++on24BitGrid;
            }
    }
    juce::MemoryBlock state;
    plugin->getStateInformation(state);
    filters->setValue(0.f);
    noise->setValue(1.f);
    plugin->setStateInformation(state.getData(), (int)state.getSize());
    const bool restored = filters->getValue() > 0.5f && noise->getValue() < 0.5f;
    if (!restored) std::puts("FAIL: the controls were not restored from the saved state");
    plugin->releaseResources();

    const double gain = 10.0 * std::log10(out / in + 1e-30);
    const double speed = (double)blocks * c.block / c.rate / seconds;
    const bool highResolution = on24BitGrid < samples / 2;
    const bool ok = std::isfinite(gain) && std::fabs(gain) < 0.5 && highResolution && restored;
    std::printf("%s  %6.0f Hz  block %4d  %d in %d out  %s%s%s  gain %+.2f dB  %s  %.1fx real time\n", ok ? "ok  " : "FAIL", c.rate,
                c.block, c.inputs, c.outputs, c.sixteenBit ? "16-bit" : "float ", c.doublePrecision ? "  64-bit path" : "", c.restart ? "  restarted" : "", gain,
                highResolution ? "beyond 24-bit" : "ROUNDED", speed);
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

    // rate, block, inputs, outputs, 16-bit material, 64-bit path, restart
    const Case cases[] = {
        {44100, 512, 2, 2, false, false, false},  {44100, 512, 2, 2, true, false, false},
        {44100, 512, 1, 1, true, false, false},   {44100, 512, 1, 2, false, false, false},
        {44100, 512, 2, 2, true, true, false},    {44100, 64, 2, 2, false, false, true},
        {48000, 480, 2, 2, false, false, false},  {48000, 512, 2, 2, true, false, true},
        {88200, 1024, 2, 2, false, false, false}, {96000, 1024, 2, 2, false, true, true},
        {176400, 512, 2, 2, false, false, false}, {192000, 2048, 2, 2, false, true, false},
        {352800, 512, 2, 2, false, true, false},  {384000, 4096, 2, 2, false, false, false},
    };
    bool ok = true;
    for (const auto& c : cases)
        ok = (c.doublePrecision ? run<double>(formats, *found[0], c) : run<float>(formats, *found[0], c)) && ok;
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
