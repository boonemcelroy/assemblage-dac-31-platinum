// Assemblage DAC 3.1 Platinum emulation
// PluginProcessor.h - host-facing wrapper. There are two controls: one chooses
// between the original and the new PMD-200 filters, the other turns the unit's
// background noise on or off. Both are host parameters, so they can be
// automated, and both are saved with the session.

#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "AssemblageDAC.h"

class AssemblageProcessor final : public juce::AudioProcessor {
public:
    AssemblageProcessor();
    ~AssemblageProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "wavRely Assemblage DAC 3.1 Platinum"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioParameterBool& newFiltersParameter() const { return *newFilters_; }
    juce::AudioParameterBool& noiseParameter() const { return *noise_; }

    // Front-panel status for the editor (read on the message thread).
    bool lockLed() const { return locked_.load(std::memory_order_relaxed); }
    bool hdcdLed() const { return hdcd_.load(std::memory_order_relaxed); }
    double currentRate() const { return rate_.load(std::memory_order_relaxed); }

private:
    template <typename Sample>
    void processAudio(juce::AudioBuffer<Sample>&);

    assemblage::AssemblageDAC dac_;
    juce::AudioParameterBool* newFilters_; // owned by the base class
    juce::AudioParameterBool* noise_;      // owned by the base class
    std::atomic<bool> locked_ {false};
    std::atomic<bool> hdcd_ {false};
    std::atomic<double> rate_ {0.0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AssemblageProcessor)
};
