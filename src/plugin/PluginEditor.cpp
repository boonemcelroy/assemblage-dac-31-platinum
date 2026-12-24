// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.cpp - front panel drawing, status lights and the two working buttons.

#include "PluginEditor.h"

#include <BinaryData.h>

namespace {
// The images are rendered at twice this size, for high-DPI screens.
constexpr int kWidth = 1120, kHeight = 234;

// Positions in faceplate units; keep in step with art/render_faceplate.py.
constexpr float kPlateWidth = 1800.f;
constexpr float kPixelsPerUnit = static_cast<float>(kWidth) / kPlateWidth;
constexpr juce::Point<float> kLockCentre {1479.f, 268.f};
constexpr juce::Point<float> kHdcdCentre {1567.f, 269.f};
constexpr juce::Point<float> kPhaseCentre {595.f, 268.f};
constexpr juce::Point<float> kMuteCentre {1231.f, 268.f};
constexpr juce::Point<float> kFilterButtonCentre {523.f, 268.f};
constexpr juce::Point<float> kNoiseButtonCentre {1303.f, 269.f};
constexpr float kButtonCapRadius = 18.f;
constexpr float kButtonClickRadius = 26.f; // a little beyond the hole, easier to hit

// Captions under the buttons that work, in the panel's own lettering.
constexpr juce::Point<float> kFilterCaptionCentre {559.f, 318.f};
constexpr juce::Point<float> kNoiseCaptionCentre {1267.f, 318.f};
constexpr float kCaptionHeight = 17.f;
}  // namespace

bool PanelButton::hitTest(int x, int y) {
    return getLocalBounds().toFloat().getCentre().getDistanceFrom({static_cast<float>(x), static_cast<float>(y)}) <=
           static_cast<float>(getWidth()) / 2.f;
}

void PanelButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto cap = getLocalBounds().toFloat().withSizeKeepingCentre(2.f * capRadius_, 2.f * capRadius_);
    if (down) {
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(cap);
    } else if (highlighted) {
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.fillEllipse(cap);
    }
}

AssemblageEditor::AssemblageEditor(AssemblageProcessor& p)
    : AudioProcessorEditor(&p),
      processor_(p),
      faceplate_(juce::ImageCache::getFromMemory(BinaryData::faceplate_png, BinaryData::faceplate_pngSize)),
      lockLed_(juce::ImageCache::getFromMemory(BinaryData::led_lock_png, BinaryData::led_lock_pngSize)),
      hdcdLed_(juce::ImageCache::getFromMemory(BinaryData::led_hdcd_png, BinaryData::led_hdcd_pngSize)),
      phaseLed_(juce::ImageCache::getFromMemory(BinaryData::led_phase_png, BinaryData::led_phase_pngSize)),
      muteLed_(juce::ImageCache::getFromMemory(BinaryData::led_mute_png, BinaryData::led_mute_pngSize)),
      captionFont_(juce::FontOptions(juce::Typeface::createSystemTypefaceFor(BinaryData::Cabin_ttf, BinaryData::Cabin_ttfSize))
                       .withHeight(kCaptionHeight * kPixelsPerUnit)),
      filterButton_("PMD-200 filters", kButtonCapRadius * kPixelsPerUnit),
      noiseButton_("Noise", kButtonCapRadius * kPixelsPerUnit),
      filterAttachment_(p.newFiltersParameter(), filterButton_),
      noiseAttachment_(p.noiseParameter(), noiseButton_),
      lock_(p.lockLed()),
      hdcd_(p.hdcdLed()),
      newFilters_(p.newFiltersParameter().get()),
      noise_(p.noiseParameter().get()) {
    setOpaque(true);
    captionFont_.setExtraKerningFactor(0.08f);
    filterButton_.setTooltip("Switches the PMD-200 filters. Light on: new filters. Light off: the original filters.");
    noiseButton_.setTooltip("Turns the unit's background noise on or off. Light on: noise muted. The rest of the sound stays the same.");
    addAndMakeVisible(filterButton_);
    addAndMakeVisible(noiseButton_);
    filterAttachment_.sendInitialUpdate();
    noiseAttachment_.sendInitialUpdate();
    setSize(kWidth, kHeight);
    startTimerHz(30);
}

void AssemblageEditor::resized() {
    placeButton(filterButton_, kFilterButtonCentre);
    placeButton(noiseButton_, kNoiseButtonCentre);
}

void AssemblageEditor::placeButton(PanelButton& button, juce::Point<float> centre) {
    const float diameter = 2.f * kButtonClickRadius * kPixelsPerUnit;
    button.setBounds(juce::Rectangle<float>(diameter, diameter).withCentre(centre * kPixelsPerUnit).toNearestInt());
}

void AssemblageEditor::timerCallback() {
    const bool lock = processor_.lockLed();
    const bool hdcd = processor_.hdcdLed();
    const bool newFilters = processor_.newFiltersParameter().get();
    const bool noise = processor_.noiseParameter().get();
    if (lock != lock_ || hdcd != hdcd_ || newFilters != newFilters_ || noise != noise_) {
        lock_ = lock;
        hdcd_ = hdcd;
        newFilters_ = newFilters;
        noise_ = noise;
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

void AssemblageEditor::drawCaption(juce::Graphics& g, const juce::String& text, juce::Point<float> centre) const {
    g.setFont(captionFont_);
    g.setColour(juce::Colour(0xffdededb));
    g.drawText(text, juce::Rectangle<float>(200.f, 24.f).withCentre(centre * kPixelsPerUnit), juce::Justification::centred, false);
}

void AssemblageEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(faceplate_, getLocalBounds().toFloat());
    if (lock_) drawLitLed(g, lockLed_, kLockCentre);
    if (hdcd_) drawLitLed(g, hdcdLed_, kHdcdCentre);
    if (newFilters_) drawLitLed(g, phaseLed_, kPhaseCentre);
    if (!noise_) drawLitLed(g, muteLed_, kMuteCentre);

    drawCaption(g, newFilters_ ? "FILTERS: NEW" : "FILTERS: OLD", kFilterCaptionCentre);
    drawCaption(g, noise_ ? "NOISE: ON" : "NOISE: OFF", kNoiseCaptionCentre);
}
