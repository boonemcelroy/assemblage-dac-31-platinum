// Assemblage DAC 3.1 Platinum emulation
// PluginEditor.cpp - front panel drawing (status indicators only).

#include "PluginEditor.h"

AssemblageEditor::AssemblageEditor(AssemblageProcessor& p) : AudioProcessorEditor(&p), processor_(p) {
    setSize(720, 150);
    startTimerHz(15);
}

void AssemblageEditor::timerCallback() {
    const bool lock = processor_.lockLed();
    const bool hdcd = processor_.hdcdLed();
    const double rate = processor_.currentRate();
    if (lock != lock_ || hdcd != hdcd_ || std::abs(rate - rate_) > 0.5) {
        lock_ = lock;
        hdcd_ = hdcd;
        rate_ = rate;
        repaint();
    }
}

void AssemblageEditor::drawLed(juce::Graphics& g, juce::Point<float> c, bool on, juce::Colour colour,
                               const juce::String& label) {
    const float r = 4.5f;
    if (on) {
        g.setColour(colour.withAlpha(0.25f));
        g.fillEllipse(c.x - r * 2.6f, c.y - r * 2.6f, r * 5.2f, r * 5.2f);
    }
    g.setColour(on ? colour : colour.darker(2.2f).withSaturation(0.35f));
    g.fillEllipse(c.x - r, c.y - r, r * 2.f, r * 2.f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawEllipse(c.x - r, c.y - r, r * 2.f, r * 2.f, 1.0f);

    g.setColour(juce::Colour(0xff2a2a2a));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText(label, juce::Rectangle<float>(c.x - 30.f, c.y + 9.f, 60.f, 12.f), juce::Justification::centred);
}

void AssemblageEditor::paint(juce::Graphics& g) {
    auto bounds = getLocalBounds().toFloat();

    // Brushed aluminium faceplate
    juce::ColourGradient plate(juce::Colour(0xffd9dadc), 0, 0, juce::Colour(0xffaeb0b3), 0, bounds.getHeight(), false);
    plate.addColour(0.45, juce::Colour(0xffc8c9cb));
    g.setGradientFill(plate);
    g.fillRect(bounds);
    juce::Random brush(31);
    for (int y = 0; y < getHeight(); y += 2) {
        g.setColour(juce::Colours::white.withAlpha(0.03f + 0.05f * brush.nextFloat()));
        g.drawHorizontalLine(y, 0.f, bounds.getWidth());
    }
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawRect(bounds, 2.f);

    // Wordmark
    g.setColour(juce::Colour(0xff1d1f22));
    g.setFont(juce::FontOptions(30.f, juce::Font::bold));
    g.drawText("ASSEMBLAGE", juce::Rectangle<float>(28.f, 26.f, 300.f, 36.f), juce::Justification::left);
    g.setFont(juce::FontOptions(13.f));
    g.drawText("DIGITAL TO ANALOG CONVERTER", juce::Rectangle<float>(30.f, 62.f, 320.f, 16.f), juce::Justification::left);
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawText("DAC 3.1  PLATINUM", juce::Rectangle<float>(30.f, 86.f, 320.f, 18.f), juce::Justification::left);
    g.setFont(juce::FontOptions(9.5f));
    g.setColour(juce::Colour(0xff4a4c50));
    g.drawText(juce::String(juce::CharPointer_UTF8("PMD-200 HDCD  \xc2\xb7  4 \xc3\x97 PCM1704K  \xc2\xb7  BALANCED  \xc2\xb7  EMULATION")),
               juce::Rectangle<float>(30.f, 110.f, 330.f, 14.f), juce::Justification::left);

    // Indicator row, as on the unit: input, lock, phase, de-emphasis, HDCD
    const float y = 58.f;
    const auto red = juce::Colour(0xffff3b30);
    const auto green = juce::Colour(0xff3cff6a);
    const auto amber = juce::Colour(0xffffb020);
    drawLed(g, {390.f, y}, lock_, green, "COAX");
    drawLed(g, {445.f, y}, lock_, green, "LOCK");
    drawLed(g, {500.f, y}, false, red, "INVERT");
    drawLed(g, {555.f, y}, false, amber, "DE-EMPH");
    drawLed(g, {610.f, y}, hdcd_, juce::Colour(0xff4aa8ff), "HDCD");
    drawLed(g, {665.f, y}, true, red, "POWER");

    // Maker's mark
    g.setColour(juce::Colour(0xff3a3c40));
    g.setFont(juce::FontOptions(10.f, juce::Font::bold));
    g.drawText("wavRely", juce::Rectangle<float>(bounds.getWidth() - 110.f, 124.f, 90.f, 14.f), juce::Justification::right);

    // Sample-rate readout under the LEDs
    g.setColour(juce::Colour(0xff3a3c40));
    g.setFont(juce::FontOptions(10.f));
    const juce::String rateText = rate_ > 0.0 ? juce::String(rate_ / 1000.0, 1) + " kHz" : juce::String("--");
    g.drawText(rateText, juce::Rectangle<float>(380.f, 100.f, 300.f, 14.f), juce::Justification::centred);
}
