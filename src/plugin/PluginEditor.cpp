// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.cpp - front panel drawing (status indicators only).

#include "PluginEditor.h"

#include <BinaryData.h>

namespace {
// The images are rendered at twice this size, for high-DPI screens.
constexpr int kWidth = 1120, kHeight = 234;

// LED centres in faceplate units; keep in step with art/render_faceplate.py.
constexpr float kPlateWidth = 1800.f;
constexpr juce::Point<float> kLockCentre {1479.f, 268.f};
constexpr juce::Point<float> kHdcdCentre {1567.f, 269.f};
}  // namespace

AssemblageEditor::AssemblageEditor(AssemblageProcessor& p)
    : AudioProcessorEditor(&p),
      processor_(p),
      faceplate_(juce::ImageCache::getFromMemory(BinaryData::faceplate_png, BinaryData::faceplate_pngSize)),
      lockLed_(juce::ImageCache::getFromMemory(BinaryData::led_lock_png, BinaryData::led_lock_pngSize)),
      hdcdLed_(juce::ImageCache::getFromMemory(BinaryData::led_hdcd_png, BinaryData::led_hdcd_pngSize)),
      lock_(p.lockLed()),
      hdcd_(p.hdcdLed()) {
    setOpaque(true);
    setSize(kWidth, kHeight);
    startTimerHz(15);
}

void AssemblageEditor::timerCallback() {
    const bool lock = processor_.lockLed();
    const bool hdcd = processor_.hdcdLed();
    if (lock != lock_ || hdcd != hdcd_) {
        lock_ = lock;
        hdcd_ = hdcd;
        repaint();
    }
}

void AssemblageEditor::drawLitLed(juce::Graphics& g, const juce::Image& overlay, juce::Point<float> centre) const {
    // Same whole-pixel placement as cut_overlay() in art/render_faceplate.py,
    // so the overlay lands exactly where it was cut from.
    const float pixelsPerUnit = static_cast<float>(faceplate_.getWidth()) / kPlateWidth;
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(faceplate_.getWidth());
    const int left = juce::roundToInt(centre.x * pixelsPerUnit) - overlay.getWidth() / 2;
    const int top = juce::roundToInt(centre.y * pixelsPerUnit) - overlay.getHeight() / 2;
    g.drawImageTransformed(overlay, juce::AffineTransform::translation(static_cast<float>(left), static_cast<float>(top))
                                        .scaled(scale));
}

void AssemblageEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(faceplate_, getLocalBounds().toFloat());
    if (lock_) drawLitLed(g, lockLed_, kLockCentre);
    if (hdcd_) drawLitLed(g, hdcdLed_, kHdcdCentre);
}
