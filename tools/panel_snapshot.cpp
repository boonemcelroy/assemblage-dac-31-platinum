// Saves the plugin's front panel as PNG files, without a host or a screen:
//   panel_snapshot <output folder>
// Writes panel-idle.png and panel-playing.png (LOCK lit) at normal size and
// panel-playing@2x.png as a high-DPI screen shows it, and that also with
// the new filters on and then the noise off, set through the panel's buttons.

#include <iostream>

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace {
bool save(AssemblageProcessor& processor, const juce::File& file, float scale) {
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, scale);
    file.deleteFile();
    juce::FileOutputStream stream(file);
    const bool ok = stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
    std::cout << (ok ? "wrote " : "FAILED ") << file.getFullPathName() << " " << image.getWidth() << "x"
              << image.getHeight() << "\n";
    return ok;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: panel_snapshot <output folder>\n";
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    folder.createDirectory();

    AssemblageProcessor processor;
    bool ok = save(processor, folder.getChildFile("panel-idle.png"), 1.f);

    processor.setPlayConfigDetails(2, 2, 44100.0, 512);
    processor.prepareToPlay(44100.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    for (int block = 0; block < 20; ++block) {
        for (int i = 0; i < 512; ++i) {
            const float x = 0.25f * std::sin(0.1f * static_cast<float>(block * 512 + i));
            buffer.setSample(0, i, x);
            buffer.setSample(1, i, x);
        }
        processor.processBlock(buffer, midi);
    }
    ok = save(processor, folder.getChildFile("panel-playing.png"), 1.f) && ok;
    ok = save(processor, folder.getChildFile("panel-playing@2x.png"), 2.f) && ok;

    // Press each button the way a user does, and check it reached its own
    // parameter only and survives a save and reload.
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    editor->setVisible(true);
    const auto press = [&](const char* name, int x, int y, bool newFilters, bool noise) {
        auto* button = dynamic_cast<juce::Button*>(editor->getComponentAt(x, y));
        if (button == nullptr) {
            std::cout << "FAILED no button at the " << name << " position\n";
            return false;
        }
        button->setToggleState(!button->getToggleState(), juce::sendNotificationSync);
        juce::MemoryBlock state;
        processor.getStateInformation(state);
        AssemblageProcessor reloaded;
        reloaded.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        bool works = true;
        for (auto* p : {&processor, &reloaded})
            works = works && p->newFiltersParameter().get() == newFilters && p->noiseParameter().get() == noise;
        std::cout << (works ? "ok " : "FAILED ") << name << " button, parameter and saved state\n";
        return works;
    };
    ok = press("PHASE", 325, 167, true, true) && ok;
    ok = save(processor, folder.getChildFile("panel-new-filters@2x.png"), 2.f) && ok;
    ok = press("MUTE", 811, 167, true, false) && ok;
    ok = save(processor, folder.getChildFile("panel-noise-off@2x.png"), 2.f) && ok;
    return ok ? 0 : 1;
}
