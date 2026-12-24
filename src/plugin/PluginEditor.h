// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.h - the front panel, a Blender render of the real faceplate
// (see art/). The panel shows the unit powered up with the XLR input selected;
// the LOCK and HDCD lights follow the audio. The PHASE button switches the
// PMD-200 filters, and its 180 degree light is on for the new ones. The MUTE
// button mutes the unit's background noise, and its light is on while the noise
// is muted. The other buttons are part of the picture.

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"

// A clickable area over a button in the picture; the picture shows the button,
// this only darkens the cap while it is held down.
class PanelButton final : public juce::Button {
public:
    PanelButton(const juce::String& name, float capRadius) : juce::Button(name), capRadius_(capRadius) {
        setClickingTogglesState(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    bool hitTest(int x, int y) override;
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    float capRadius_;
};

class AssemblageEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AssemblageEditor(AssemblageProcessor&);
    ~AssemblageEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void placeButton(PanelButton&, juce::Point<float> centre);
    void drawCaption(juce::Graphics&, const juce::String& text, juce::Point<float> centre) const;
    void drawLitLed(juce::Graphics&, const juce::Image& overlay, juce::Point<float> centre) const;

    AssemblageProcessor& processor_;
    juce::Image faceplate_, lockLed_, hdcdLed_, phaseLed_, muteLed_;
    juce::Font captionFont_;
    PanelButton filterButton_, noiseButton_;
    juce::ButtonParameterAttachment filterAttachment_, noiseAttachment_;
    juce::TooltipWindow tooltips_ {this};
    bool lock_ = false, hdcd_ = false, newFilters_ = false, noise_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AssemblageEditor)
};
