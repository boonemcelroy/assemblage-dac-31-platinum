// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.h - the front panel, a Blender render of the real faceplate
// (see art/). Indicators only: the emulation has no user controls, so the
// buttons are part of the picture. The panel shows the unit powered up with
// the XLR input selected; the LOCK and HDCD lights follow the audio.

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
    void drawLitLed(juce::Graphics&, const juce::Image& overlay, juce::Point<float> centre) const;

    AssemblageProcessor& processor_;
    juce::Image faceplate_, lockLed_, hdcdLed_;
    bool lock_ = false, hdcd_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AssemblageEditor)
};
