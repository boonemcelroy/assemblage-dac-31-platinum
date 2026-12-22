// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.h - the front panel. Indicators only: the emulation has no
// user controls, so the buttons are drawn but do nothing, as if the unit's
// panel were left at its power-up state (input auto-select, phase normal,
// mute off).

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"

class AssemblageEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AssemblageEditor(AssemblageProcessor&);
    ~AssemblageEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override {}

private:
    void timerCallback() override;
    void drawLed(juce::Graphics& g, juce::Point<float> centre, bool on, juce::Colour colour, const juce::String& label);

    AssemblageProcessor& processor_;
    bool lock_ = false, hdcd_ = false;
    double rate_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AssemblageEditor)
};
