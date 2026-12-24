// Assemblage DAC 3.1 Platinum emulation
// PluginProcessor.cpp

#include "PluginProcessor.h"
#include "PluginEditor.h"

AssemblageProcessor::AssemblageProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      newFilters_(new juce::AudioParameterBool({"newFilters", 1}, "New PMD-200 Filters", false)),
      noise_(new juce::AudioParameterBool({"noise", 1}, "Noise", true)) {
    addParameter(newFilters_);
    addParameter(noise_);
}

void AssemblageProcessor::prepareToPlay(double sampleRate, int) {
    dac_.setNewFilters(newFilters_->get());
    dac_.setNoise(noise_->get());
    dac_.prepare(sampleRate);
    setLatencySamples(dac_.latencySamples());
    rate_.store(sampleRate);
    locked_.store(false);
    hdcd_.store(false);
}

void AssemblageProcessor::reset() {
    dac_.reset();
}

bool AssemblageProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    // Matching channels, or a mono source feeding both channels of the unit.
    const auto in = layouts.getMainInputChannelSet();
    return in == out || in == juce::AudioChannelSet::mono();
}

void AssemblageProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    processAudio(buffer);
}

void AssemblageProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer&) {
    processAudio(buffer);
}

template <typename Sample>
void AssemblageProcessor::processAudio(juce::AudioBuffer<Sample>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch) {
        if (numIn == 1) buffer.copyFrom(ch, 0, buffer, 0, 0, buffer.getNumSamples());
        else buffer.clear(ch, 0, buffer.getNumSamples());
    }

    const int channels = juce::jmin(2, numOut);
    dac_.setNewFilters(newFilters_->get());
    dac_.setNoise(noise_->get());
    dac_.process(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());

    locked_.store(true, std::memory_order_relaxed);
    hdcd_.store(dac_.hdcdActive(), std::memory_order_relaxed);
}

double AssemblageProcessor::getTailLengthSeconds() const {
    const double sr = getSampleRate();
    return sr > 0.0 ? (double)dac_.latencySamples() / sr : 0.0;
}

void AssemblageProcessor::getStateInformation(juce::MemoryBlock& data) {
    juce::XmlElement state("AssemblageDAC31");
    state.setAttribute("newFilters", newFilters_->get());
    state.setAttribute("noise", noise_->get());
    copyXmlToBinary(state, data);
}

void AssemblageProcessor::setStateInformation(const void* data, int size) {
    // Sessions saved before a control existed open with its default: the
    // original filters, and the noise on.
    const auto state = getXmlFromBinary(data, size);
    if (state != nullptr && state->hasTagName("AssemblageDAC31")) {
        newFilters_->setValueNotifyingHost(state->getBoolAttribute("newFilters", false) ? 1.f : 0.f);
        noise_->setValueNotifyingHost(state->getBoolAttribute("noise", true) ? 1.f : 0.f);
    }
}

juce::AudioProcessorEditor* AssemblageProcessor::createEditor() {
    return new AssemblageEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new AssemblageProcessor();
}
