// Saves the plugin's front panel as PNG files, without a host or a screen:
//   panel_snapshot <output folder>
// Writes panel-idle.png and panel-playing.png (LOCK lit) at normal size and
// panel-playing@2x.png as a high-DPI screen shows it, the last one also with
// the new filters on, set by clicking the panel's button.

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

    // Press the filter button the way a user does, and check it reached the
    // parameter and survives a save and reload.
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    editor->setVisible(true);
    auto* button = dynamic_cast<juce::Button*>(editor->getComponentAt(325, 167));
    if (button == nullptr) {
        std::cout << "FAILED no button at the PHASE position\n";
        return 1;
    }
    button->setToggleState(!button->getToggleState(), juce::sendNotificationSync);
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    AssemblageProcessor reloaded;
    reloaded.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const bool works = processor.newFiltersParameter().get() && reloaded.newFiltersParameter().get();
    std::cout << (works ? "ok" : "FAILED") << " button, parameter and saved state\n";
    ok = save(processor, folder.getChildFile("panel-new-filters@2x.png"), 2.f) && ok && works;
    return ok ? 0 : 1;
}
